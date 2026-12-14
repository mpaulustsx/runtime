#include "ops_world.h"
#include "../runtime/value.h"
#include "../runtime/logging.h"
#include "../runtime/runtime.h"
#include "../runtime/sqfop.h"
#include "../runtime/frame.h"
#include "../runtime/context.h"
#include "../runtime/d_string.h"
#include "../runtime/d_scalar.h"
#include "../runtime/d_boolean.h"
#include "../runtime/d_array.h"
#include "../runtime/d_code.h"
#include "../runtime/vec.h"

#include "object.h"
#include "d_object.h"
#include "d_location.h"

#include <string>
#include <string_view>
#include <cmath>
#include <array>
#include <vector>
#include <optional>
#include <algorithm>
#include <cctype>
#include <unordered_map>
#include <cstdio>

namespace err = logmessage::runtime;
using namespace sqf::runtime;
using namespace sqf::types;

namespace
{
    // = = = = = = = = = = = = = = = = Control flow = = = = = = = = = = = = = = = =
    //
    // Loops (forEach, for, while, count, select, findIf, apply, ...) run their
    // body in one frame whose exit behavior advances to the next iteration
    // once the body reaches its end. `continue` therefore pops every frame
    // stacked on top of the innermost loop body (then-blocks, switch cases,
    // called code, ...) and seeks that body to its end, which makes the
    // runtime enact the exit behavior exactly as if the body had finished
    // normally. The value the operator returns is pushed onto the loop
    // body's (now cleared) value stack and becomes the iteration's result.

    // Pops the top-most frame of the active context, dropping the values it
    // left on the value stack first so the frame below continues with only
    // its own values - the same clean-up the runtime does when a frame ends.
    void pop_frame_clean(runtime& runtime)
    {
        auto& context = runtime.context_active();
        context.clear_values();
        context.pop_frame();
    }

    value continue_impl(runtime& runtime, value::cref result, bool explicit_result)
    {
        auto& context = runtime.context_active();
        size_t frames_above = 0;
        auto it = context.frames_rbegin();
        for (; it != context.frames_rend(); ++it, ++frames_above)
        {
            auto behavior = it->exit_behavior();
            if (behavior && behavior->loop() != frame::behavior::loop_kind::none)
            {
                break;
            }
        }
        if (it == context.frames_rend())
        {
            // Arma ignores a continue outside of any loop; say so, then do
            // nothing so the surrounding code carries on.
            runtime.__logmsg(err::WarningMessage(context.current_frame().diag_info_from_position(), "continue", "Not inside of a loop, ignored."));
            return {};
        }
        auto kind = it->exit_behavior()->loop();
        for (size_t i = 0; i < frames_above; ++i)
        {
            pop_frame_clean(runtime);
        }
        context.clear_values();
        context.current_frame().seek(0, frame::seekpos::end);
        if (explicit_result)
        {
            return result;
        }
        // count/select/findIf expect a boolean per iteration: skipping an
        // iteration counts as "not matched" there.
        return kind == frame::behavior::loop_kind::predicate ? value(false) : value();
    }
    value continue_(runtime& runtime)
    {
        return continue_impl(runtime, {}, false);
    }
    value continuewith_any(runtime& runtime, value::cref right)
    {
        return continue_impl(runtime, right, true);
    }

    value breakto_string(runtime& runtime, value::cref right)
    {
        auto target_scope = right.data<d_string, std::string>();
        auto& context = runtime.context_active();
        size_t frames_above = 0;
        for (auto it = context.frames_rbegin(); it != context.frames_rend(); ++it, ++frames_above)
        {
            if (it->scope_name() == target_scope)
            {
                // Unlike breakOut, the named scope itself survives: execution
                // continues inside it, right after the statement that entered
                // the inner scopes.
                for (size_t i = 0; i < frames_above; ++i)
                {
                    pop_frame_clean(runtime);
                }
                return {};
            }
        }
        runtime.__logmsg(err::ScopeNameNotFound(context.current_frame().diag_info_from_position(), target_scope));
        return {};
    }

    // = = = = = = = = = = = = = = = = World model = = = = = = = = = = = = = = = =
    //
    // No terrain, roads or terrain objects are loaded in this headless engine:
    // the world is a flat, dry plane at height 0. ASL, ATL and AGL therefore
    // all mean the same position (consistent with getPos/getPosATL/setPos in
    // ops_object.cpp), and an object's model centre (getPosWorld) is its
    // position too.
    //
    // Orientation: an object's heading lives in object::direction (getDir/
    // setDir). The full frame - vectorDir and vectorUp, as set by setVectorDir/
    // setVectorUp/setVectorDirAndUp - is kept in a side table keyed by the
    // object's netid (never reused), together with the heading it implies.
    // When setDir changed the heading since, the frame is rebuilt from the
    // heading alone (pitch and bank are reset, the way setDir does in Arma),
    // so getDir and vectorDir always agree.
    //
    // Model space follows Arma: x = right, y = forward (vectorDir), z = up
    // (vectorUp).

    constexpr float pi = 3.14159265358979323846f;
    float deg_to_rad(float deg) { return deg * pi / 180.0f; }
    float rad_to_deg(float rad) { return rad * 180.0f / pi; }
    float normalize_degrees(float deg)
    {
        deg = std::fmod(deg, 360.0f);
        if (deg < 0.0f) { deg += 360.0f; }
        return deg;
    }

    vec3 vadd(vec3 a, vec3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
    vec3 vsub(vec3 a, vec3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
    vec3 vmul(vec3 a, float f) { return { a.x * f, a.y * f, a.z * f }; }
    float vdot(vec3 a, vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    vec3 vcross(vec3 a, vec3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    float vlen(vec3 a) { return std::sqrt(vdot(a, a)); }
    constexpr float vector_epsilon = 1e-6f;
    std::optional<vec3> vnormalized(vec3 a)
    {
        auto len = vlen(a);
        if (len < vector_epsilon) { return {}; }
        return vmul(a, 1.0f / len);
    }
    // Drops float noise such as cos(90deg) = -4.37e-8 so headings that are
    // exact in degrees produce exact vectors.
    float clean(float f) { return std::abs(f) < vector_epsilon ? 0.0f : f; }

    value to_value(vec3 v)
    {
        auto arr = std::make_shared<d_array>();
        arr->push_back(clean(v.x));
        arr->push_back(clean(v.y));
        arr->push_back(clean(v.z));
        return value(arr);
    }
    value zero_vector() { return to_value({ 0, 0, 0 }); }

    sqf::runtime::diagnostics::diag_info diag(runtime& runtime)
    {
        return runtime.context_active().current_frame().diag_info_from_position();
    }

    class world_storage : public sqf::runtime::runtime::datastorage
    {
    public:
        struct orientation
        {
            vec3 dir;
            vec3 up;
            // The object::direction value this frame was stored with.
            float heading;
        };
        std::unordered_map<size_t, orientation> orientations;
        // Mission date [year, month, day, hour, minute]. No mission calendar
        // runs here, so it only changes through setDate.
        std::array<float, 5> date{ 2024.0f, 1.0f, 1.0f, 12.0f, 0.0f };
        virtual ~world_storage() override {}
    };

    struct basis
    {
        vec3 right;
        vec3 dir;
        vec3 up;
    };
    basis heading_basis(float heading)
    {
        auto rad = deg_to_rad(heading);
        vec3 dir{ clean(std::sin(rad)), clean(std::cos(rad)), 0.0f };
        vec3 up{ 0.0f, 0.0f, 1.0f };
        return { vcross(dir, up), dir, up };
    }
    basis orientation_of(runtime& runtime, const object& obj)
    {
        auto& storage = runtime.storage<world_storage>();
        auto it = storage.orientations.find(obj.netid());
        if (it != storage.orientations.end() && it->second.heading == obj.direction())
        {
            return { vcross(it->second.dir, it->second.up), it->second.dir, it->second.up };
        }
        return heading_basis(obj.direction());
    }
    // Expects an orthonormal dir/up pair.
    void store_orientation(runtime& runtime, object& obj, vec3 dir, vec3 up)
    {
        float heading = obj.direction();
        if (std::abs(dir.x) > vector_epsilon || std::abs(dir.y) > vector_epsilon)
        {
            heading = normalize_degrees(rad_to_deg(std::atan2(dir.x, dir.y)));
        }
        obj.direction(heading);
        runtime.storage<world_storage>().orientations[obj.netid()] = { dir, up, heading };
    }
    // Makes `other` perpendicular to `keep` (both normalized). Falls back to
    // the given candidates when `other` is (anti)parallel to `keep`.
    std::optional<vec3> perpendicular_to(vec3 keep, vec3 other, std::initializer_list<vec3> fallbacks)
    {
        auto candidate = vnormalized(vsub(other, vmul(keep, vdot(other, keep))));
        if (candidate.has_value()) { return candidate; }
        for (auto fallback : fallbacks)
        {
            candidate = vnormalized(vsub(fallback, vmul(keep, vdot(fallback, keep))));
            if (candidate.has_value()) { return candidate; }
        }
        return {};
    }

    vec3 model_to_world(const basis& b, vec3 origin, vec3 model)
    {
        return vadd(origin, vadd(vmul(b.right, model.x), vadd(vmul(b.dir, model.y), vmul(b.up, model.z))));
    }
    vec3 world_to_model(const basis& b, vec3 origin, vec3 world)
    {
        auto d = vsub(world, origin);
        return { vdot(d, b.right), vdot(d, b.dir), vdot(d, b.up) };
    }

    // Argument helpers. Null objects are reported as a weak error - most
    // getters below then return the default Arma returns for objNull.
    std::shared_ptr<object> object_of(runtime& runtime, value::cref val, bool report = true)
    {
        auto obj = val.data<d_object>();
        if (obj->is_null())
        {
            if (report)
            {
                runtime.__logmsg(err::ExpectedNonNullValueWeak(diag(runtime)));
            }
            return {};
        }
        return obj->value();
    }
    // A 2D/3D position array (a 2D one is on the ground, z = 0).
    std::optional<vec3> position_of(runtime& runtime, value::cref val)
    {
        auto arr = val.data<d_array>();
        if (!arr->check_type(runtime, t_scalar(), 2, 3))
        {
            return {};
        }
        return vec3(*arr);
    }
    // A position array or an object's position.
    std::optional<vec3> position_or_object(runtime& runtime, value::cref val)
    {
        if (val.is<t_object>())
        {
            auto obj = object_of(runtime, val);
            if (!obj) { return {}; }
            return obj->position();
        }
        if (val.is<t_array>())
        {
            return position_of(runtime, val);
        }
        runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_array(), val.type()));
        return {};
    }

    bool iequals(std::string_view a, std::string_view b)
    {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char l, char r) {
            return std::tolower(static_cast<unsigned char>(l)) == std::tolower(static_cast<unsigned char>(r));
        });
    }
    // isKindOf over the loaded config, case-insensitive like Arma.
    bool config_kind_of(runtime& runtime, const sqf::runtime::config& conf, std::string_view type)
    {
        auto nav = conf.navigate(runtime.confighost());
        while (!nav.empty())
        {
            if (iequals(nav->name, type)) { return true; }
            nav = nav.parent_inherited();
        }
        return false;
    }
    // Type filter used by nearObjects/nearEntities/entities: isKindOf
    // semantics when the object's class is known to the loaded config. An
    // object whose class is not in the config (no CfgVehicles loaded, or
    // classname checks disabled) only matches its own type name. "" and
    // "All" (the root of every CfgVehicles class) match everything.
    bool object_kind_of(runtime& runtime, const object& obj, std::string_view type)
    {
        if (type.empty() || iequals(type, "All")) { return true; }
        auto conf = obj.config();
        if (!conf.navigate(runtime.confighost()).empty())
        {
            return config_kind_of(runtime, conf, type);
        }
        // Without config (classname check off) only the class name is
        // known. Units (createUnit/createAgent/player) still are men.
        if (iequals(type, "CAManBase") || iequals(type, "Man"))
        {
            return !obj.is_vehicle() || iequals(conf.name(), type);
        }
        return iequals(conf.name(), type);
    }
    bool object_kind_of_any(runtime& runtime, const object& obj, const std::vector<std::string>& types)
    {
        if (types.empty()) { return true; }
        return std::any_of(types.begin(), types.end(), [&](const std::string& type) { return object_kind_of(runtime, obj, type); });
    }
    bool is_man(runtime& runtime, const object& obj)
    {
        auto conf = obj.config();
        if (!conf.navigate(runtime.confighost()).empty())
        {
            return config_kind_of(runtime, conf, "CAManBase") || config_kind_of(runtime, conf, "Man");
        }
        return !obj.is_vehicle();
    }
    bool is_crew(const object& obj)
    {
        auto parent = obj.parent_object();
        return parent && !parent->is_null();
    }
    // Reads a type filter given as "type" or ["type", ...].
    std::optional<std::vector<std::string>> type_filter_of(runtime& runtime, value::cref val, size_t index)
    {
        std::vector<std::string> types;
        if (val.is<t_string>())
        {
            types.push_back(val.data<d_string, std::string>());
            return types;
        }
        if (val.is<t_array>())
        {
            auto arr = val.data<d_array>();
            for (size_t i = 0; i < arr->size(); ++i)
            {
                if (!arr->at(i).is<t_string>())
                {
                    runtime.__logmsg(err::ExpectedSubArrayTypeMissmatch(diag(runtime), std::array<size_t, 2>{ index, i }, t_string(), arr->at(i).type()));
                    return {};
                }
                types.push_back(arr->at(i).data<d_string, std::string>());
            }
            return types;
        }
        runtime.__logmsg(err::ExpectedArrayTypeMissmatch(diag(runtime), index, std::array<sqf::runtime::type, 2>{ t_string(), t_array() }, val.type()));
        return {};
    }

    // All objects, ordered by creation (the object storage itself reorders
    // on deletion) so every query below is deterministic.
    std::vector<std::shared_ptr<object>> all_objects(runtime& runtime)
    {
        auto& storage = runtime.storage<object::object_storage>();
        std::vector<std::shared_ptr<object>> objects(storage.begin(), storage.end());
        std::sort(objects.begin(), objects.end(), [](const auto& l, const auto& r) { return l->netid() < r->netid(); });
        return objects;
    }
    value objects_to_value(const std::vector<std::shared_ptr<object>>& objects)
    {
        auto arr = std::make_shared<d_array>();
        for (auto& obj : objects)
        {
            arr->push_back(value(std::make_shared<d_object>(obj)));
        }
        return value(arr);
    }

    // = = = = = Orientation = = = = =

    value vectordir_object(runtime& runtime, value::cref right)
    {
        auto obj = object_of(runtime, right, false);
        if (!obj) { return zero_vector(); }
        return to_value(orientation_of(runtime, *obj).dir);
    }
    value vectorup_object(runtime& runtime, value::cref right)
    {
        auto obj = object_of(runtime, right, false);
        if (!obj) { return zero_vector(); }
        return to_value(orientation_of(runtime, *obj).up);
    }
    value getdirvisual_object(runtime& runtime, value::cref right)
    {
        auto obj = object_of(runtime, right, false);
        if (!obj) { return 0.0f; }
        return obj->direction();
    }
    value setvectordir_object_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto obj = object_of(runtime, left);
        auto dir = position_of(runtime, right);
        if (!obj || !dir) { return {}; }
        auto current = orientation_of(runtime, *obj);
        auto ndir = vnormalized(*dir);
        if (!ndir) { return {}; }
        // The up vector is kept as far as possible (made perpendicular to the new direction).
        auto up = perpendicular_to(*ndir, current.up, { current.dir, vec3{ 0, 0, 1 }, vec3{ 0, 1, 0 } });
        if (!up) { return {}; }
        store_orientation(runtime, *obj, *ndir, *up);
        return {};
    }
    value setvectorup_object_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto obj = object_of(runtime, left);
        auto up = position_of(runtime, right);
        if (!obj || !up) { return {}; }
        auto current = orientation_of(runtime, *obj);
        auto nup = vnormalized(*up);
        if (!nup) { return {}; }
        // The direction is kept as far as possible (made perpendicular to the new up vector).
        auto dir = perpendicular_to(*nup, current.dir, { vmul(current.up, -1.0f), vec3{ 0, 1, 0 }, vec3{ 1, 0, 0 } });
        if (!dir) { return {}; }
        store_orientation(runtime, *obj, *dir, *nup);
        return {};
    }
    value setvectordirandup_object_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto obj = object_of(runtime, left);
        if (!obj) { return {}; }
        auto arr = right.data<d_array>();
        if (!arr->check_type(runtime, std::array<sqf::runtime::type, 2>{ t_array(), t_array() }))
        {
            return {};
        }
        auto dir = position_of(runtime, arr->at(0));
        auto up = position_of(runtime, arr->at(1));
        if (!dir || !up) { return {}; }
        auto ndir = vnormalized(*dir);
        if (!ndir) { return {}; }
        // Arma expects perpendicular vectors; the direction wins if they are not.
        auto nup = perpendicular_to(*ndir, *up, { vec3{ 0, 0, 1 }, vec3{ 0, 1, 0 } });
        if (!nup) { return {}; }
        store_orientation(runtime, *obj, *ndir, *nup);
        return {};
    }

    // = = = = = Model <-> world transforms = = = = =

    value modeltoworld_object_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto obj = object_of(runtime, left, false);
        auto model = position_of(runtime, right);
        if (!obj || !model) { return zero_vector(); }
        return to_value(model_to_world(orientation_of(runtime, *obj), obj->position(), *model));
    }
    value worldtomodel_object_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto obj = object_of(runtime, left, false);
        auto world = position_of(runtime, right);
        if (!obj || !world) { return zero_vector(); }
        return to_value(world_to_model(orientation_of(runtime, *obj), obj->position(), *world));
    }
    value vectormodeltoworld_object_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto obj = object_of(runtime, left, false);
        auto model = position_of(runtime, right);
        if (!obj || !model) { return zero_vector(); }
        return to_value(model_to_world(orientation_of(runtime, *obj), { 0, 0, 0 }, *model));
    }
    value vectorworldtomodel_object_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto obj = object_of(runtime, left, false);
        auto world = position_of(runtime, right);
        if (!obj || !world) { return zero_vector(); }
        return to_value(world_to_model(orientation_of(runtime, *obj), { 0, 0, 0 }, *world));
    }
    value velocitymodelspace_object(runtime& runtime, value::cref right)
    {
        auto obj = object_of(runtime, right, false);
        if (!obj) { return zero_vector(); }
        return to_value(world_to_model(orientation_of(runtime, *obj), { 0, 0, 0 }, obj->velocity()));
    }
    value setvelocitymodelspace_object_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto obj = object_of(runtime, left);
        auto model = position_of(runtime, right);
        if (!obj || !model) { return {}; }
        auto world = model_to_world(orientation_of(runtime, *obj), { 0, 0, 0 }, *model);
        obj->velocity({ clean(world.x), clean(world.y), clean(world.z) });
        return {};
    }
    value speed_object(runtime& runtime, value::cref right)
    {
        auto obj = object_of(runtime, right, false);
        if (!obj) { return 0.0f; }
        // km/h along the object's forward axis (negative when reversing).
        return clean(vdot(obj->velocity(), orientation_of(runtime, *obj).dir) * 3.6f);
    }

    // = = = = = Positions = = = = =

    value getposasl_object(runtime& runtime, value::cref right)
    {
        auto obj = object_of(runtime, right, false);
        if (!obj) { return zero_vector(); }
        return to_value(obj->position());
    }
    value setposasl_object_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto obj = object_of(runtime, left);
        if (!obj) { return {}; }
        auto arr = right.data<d_array>();
        if (!arr->check_type(runtime, t_scalar(), 3)) { return {}; }
        obj->position(vec3(*arr));
        return {};
    }
    // ASL <-> AGL <-> ATL conversions are the identity on a flat world at 0.
    value position_identity_array(runtime& runtime, value::cref right)
    {
        auto pos = position_of(runtime, right);
        if (!pos) { return zero_vector(); }
        return to_value(*pos);
    }
    value getterrainheightasl_array(runtime& runtime, value::cref right)
    {
        position_of(runtime, right);
        return 0.0f;
    }
    value surfacenormal_array(runtime& runtime, value::cref right)
    {
        position_of(runtime, right);
        return to_value({ 0, 0, 1 });
    }
    value false_array(runtime& runtime, value::cref right)
    {
        position_of(runtime, right);
        return false;
    }
    value false_object(runtime& runtime, value::cref right)
    {
        return false;
    }
    value istouchingground_object(runtime& runtime, value::cref right)
    {
        auto obj = object_of(runtime, right, false);
        if (!obj) { return false; }
        // Nothing simulates falling here; resting on (or within a few cm of)
        // the ground plane counts as touching it.
        return !is_crew(*obj) && obj->position().z <= 0.05f;
    }
    // Shared by `origin getPos [distance, heading]` and getRelPos: a point on
    // the ground at the given distance and compass heading from `origin`.
    value polar_position(vec3 origin, float distance, float heading)
    {
        auto rad = deg_to_rad(heading);
        return to_value({ origin.x + distance * std::sin(rad), origin.y + distance * std::cos(rad), 0.0f });
    }
    value getpos_any_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto origin = position_or_object(runtime, left);
        auto arr = right.data<d_array>();
        if (!origin) { return zero_vector(); }
        if (!arr->check_type(runtime, std::array<sqf::runtime::type, 2>{ t_scalar(), t_scalar() }))
        {
            return zero_vector();
        }
        return polar_position(*origin, arr->at(0).data<d_scalar, float>(), arr->at(1).data<d_scalar, float>());
    }
    value getrelpos_object_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto obj = object_of(runtime, left, false);
        auto arr = right.data<d_array>();
        if (!obj) { return zero_vector(); }
        if (!arr->check_type(runtime, std::array<sqf::runtime::type, 2>{ t_scalar(), t_scalar() }))
        {
            return zero_vector();
        }
        return polar_position(obj->position(), arr->at(0).data<d_scalar, float>(), obj->direction() + arr->at(1).data<d_scalar, float>());
    }
    value getreldir_object_any(runtime& runtime, value::cref left, value::cref right)
    {
        auto obj = object_of(runtime, left, false);
        auto target = position_or_object(runtime, right);
        if (!obj || !target) { return 0.0f; }
        auto from = obj->position();
        auto bearing = rad_to_deg(std::atan2(target->x - from.x, target->y - from.y));
        return normalize_degrees(bearing - obj->direction());
    }
    value eyepos_object(runtime& runtime, value::cref right)
    {
        auto obj = object_of(runtime, right, false);
        if (!obj) { return zero_vector(); }
        // Eye height of a standing man; other objects look out from the
        // centre of their (approximated, see boundingCenter) bounding box.
        auto height = is_man(runtime, *obj) ? 1.6f : 1.0f;
        return to_value(vadd(obj->position(), { 0, 0, height }));
    }
    value aimpos_object(runtime& runtime, value::cref right)
    {
        auto obj = object_of(runtime, right, false);
        if (!obj) { return zero_vector(); }
        auto height = is_man(runtime, *obj) ? 0.9f : 1.0f;
        return to_value(vadd(obj->position(), { 0, 0, height }));
    }
    value eyedirection_object(runtime& runtime, value::cref right)
    {
        auto obj = object_of(runtime, right, false);
        if (!obj) { return zero_vector(); }
        // No head animation: a unit looks where its body faces.
        return to_value(orientation_of(runtime, *obj).dir);
    }
    // The camera is fixed at the player's eyes, looking where the player
    // faces (at the origin, facing north, without a player).
    basis camera_basis(runtime& runtime, vec3& position)
    {
        auto player = runtime.storage<object::object_storage>().player();
        if (!player)
        {
            position = { 0, 0, 0 };
            return heading_basis(0.0f);
        }
        position = vadd(player->position(), { 0, 0, is_man(runtime, *player) ? 1.6f : 1.0f });
        return orientation_of(runtime, *player);
    }
    value positioncameratoworld_array(runtime& runtime, value::cref right)
    {
        auto pos = position_of(runtime, right);
        if (!pos) { return zero_vector(); }
        vec3 camera;
        auto b = camera_basis(runtime, camera);
        // Camera space: x right, y up, z forward.
        return to_value(vadd(camera, vadd(vmul(b.right, pos->x), vadd(vmul(b.up, pos->y), vmul(b.dir, pos->z)))));
    }
    value getcameraviewdirection_object(runtime& runtime, value::cref right)
    {
        auto obj = object_of(runtime, right, false);
        if (!obj) { return zero_vector(); }
        return to_value(orientation_of(runtime, *obj).dir);
    }
    value getcenterofmass_object(runtime& runtime, value::cref right)
    {
        // No PhysX mass distribution: the centre of mass is the model origin.
        object_of(runtime, right, false);
        return zero_vector();
    }
    value selectionposition_object_any(runtime& runtime, value::cref left, value::cref right)
    {
        // No models are loaded, so no named selection exists; [0,0,0] is what
        // Arma returns for a selection the model does not have.
        return zero_vector();
    }

    // = = = = = Bounding boxes = = = = =
    // No 3D models are loaded: the same fixed approximation boundingBoxReal
    // and boundingCenter in ops_object.cpp use - a man-sized box for units,
    // a generic vehicle-sized one otherwise.
    std::pair<vec3, vec3> approximate_box(bool is_vehicle)
    {
        return is_vehicle ?
            std::pair<vec3, vec3>{ { -2.5f, -4.0f, 0.0f }, { 2.5f, 4.0f, 2.0f } } :
            std::pair<vec3, vec3>{ { -0.3f, -0.3f, 0.0f }, { 0.3f, 0.3f, 1.8f } };
    }
    value box_value(bool is_vehicle)
    {
        auto box = approximate_box(is_vehicle);
        auto arr = std::make_shared<d_array>();
        arr->push_back(to_value(box.first));
        arr->push_back(to_value(box.second));
        arr->push_back(vlen(vsub(box.second, box.first)));
        return value(arr);
    }
    value null_box_value()
    {
        auto arr = std::make_shared<d_array>();
        arr->push_back(zero_vector());
        arr->push_back(zero_vector());
        arr->push_back(0.0f);
        return value(arr);
    }
    value boundingbox_object(runtime& runtime, value::cref right)
    {
        auto obj = object_of(runtime, right, false);
        if (!obj) { return null_box_value(); }
        return box_value(obj->is_vehicle());
    }
    value boundingboxreal_scalar_object(runtime& runtime, value::cref left, value::cref right)
    {
        // The clipping type (visual/shadow/geometry/general) picks an LOD of
        // the model; with no models loaded all of them are the same box.
        return boundingbox_object(runtime, right);
    }
    value sizeof_string(runtime& runtime, value::cref right)
    {
        auto type = right.data<d_string, std::string>();
        auto cfgvehicles = runtime.confighost().root() / "CfgVehicles";
        auto conf = cfgvehicles.empty() ? cfgvehicles : cfgvehicles / type;
        if (type.empty() || conf.empty())
        {
            // Arma returns 0 for a type it has no model of.
            return 0.0f;
        }
        auto man = config_kind_of(runtime, conf, "CAManBase") || config_kind_of(runtime, conf, "Man");
        auto box = approximate_box(!man);
        return vlen(vsub(box.second, box.first));
    }

    // = = = = = Terrain, water, roads, intersections = = = = =
    // The ground is the plane z = 0 (ASL). Nothing else has geometry: no
    // models are loaded, so lines never hit objects and no object occludes
    // another - only the ground itself can.

    // Where the segment from a to b first meets the ground, if it does.
    std::optional<vec3> ground_hit(vec3 a, vec3 b)
    {
        if (a.z < 0.0f) { return vec3{ a.x, a.y, 0.0f }; }
        if (b.z >= 0.0f) { return {}; }
        auto t = a.z / (a.z - b.z);
        return vec3{ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, 0.0f };
    }
    // Reads the leading [begin, end] positions of the line-intersection commands.
    bool segment_of(runtime& runtime, value::cref right, vec3& a, vec3& b)
    {
        auto arr = right.data<d_array>();
        if (arr->size() < 2)
        {
            runtime.__logmsg(err::ExpectedMinimumArraySizeMissmatch(diag(runtime), 2, arr->size()));
            return false;
        }
        for (size_t i = 0; i < 2; ++i)
        {
            if (!arr->at(i).is<t_array>())
            {
                runtime.__logmsg(err::ExpectedArrayTypeMissmatch(diag(runtime), i, t_array(), arr->at(i).type()));
                return false;
            }
        }
        auto pa = position_of(runtime, arr->at(0));
        auto pb = position_of(runtime, arr->at(1));
        if (!pa || !pb) { return false; }
        a = *pa;
        b = *pb;
        return true;
    }
    value lineintersectssurfaces_array(runtime& runtime, value::cref right)
    {
        vec3 a, b;
        auto result = std::make_shared<d_array>();
        if (!segment_of(runtime, right, a, b)) { return value(result); }
        auto hit = ground_hit(a, b);
        if (hit.has_value())
        {
            // [intersectPosASL, surfaceNormal, intersectObj, parentObject]
            auto entry = std::make_shared<d_array>();
            entry->push_back(to_value(*hit));
            entry->push_back(to_value({ 0, 0, 1 }));
            entry->push_back(value(std::make_shared<d_object>()));
            entry->push_back(value(std::make_shared<d_object>()));
            result->push_back(value(entry));
        }
        return value(result);
    }
    value lineintersectsobjs_array(runtime& runtime, value::cref right)
    {
        vec3 a, b;
        segment_of(runtime, right, a, b);
        return std::make_shared<d_array>();
    }
    value lineintersects_array(runtime& runtime, value::cref right)
    {
        vec3 a, b;
        segment_of(runtime, right, a, b);
        return false;
    }
    value terrainintersect_array(runtime& runtime, value::cref right)
    {
        vec3 a, b;
        if (!segment_of(runtime, right, a, b)) { return false; }
        return ground_hit(a, b).has_value();
    }
    value terrainintersectatasl_array(runtime& runtime, value::cref right)
    {
        vec3 a, b;
        if (!segment_of(runtime, right, a, b)) { return zero_vector(); }
        auto hit = ground_hit(a, b);
        return hit.has_value() ? to_value(*hit) : zero_vector();
    }
    value intersect_array_array(runtime& runtime, value::cref left, value::cref right)
    {
        // [object, lod] intersect [begin, end]: named selections the line
        // passes through. No models, no selections.
        vec3 a, b;
        segment_of(runtime, right, a, b);
        return std::make_shared<d_array>();
    }
    value checkvisibility_array_array(runtime& runtime, value::cref left, value::cref right)
    {
        vec3 a, b;
        if (!segment_of(runtime, right, a, b)) { return 0.0f; }
        // Only the ground can block the view: fully visible unless the line
        // runs below it.
        return ground_hit(a, b).has_value() ? 0.0f : 1.0f;
    }
    value emptyarray_any(runtime& runtime, value::cref right)
    {
        return std::make_shared<d_array>();
    }
    value objnull_any(runtime& runtime, value::cref right)
    {
        return value(std::make_shared<d_object>());
    }
    value buildingpos_object_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        // No building models, so no building has positions: -1 lists none,
        // any index is the [0,0,0] Arma returns for a missing one.
        if (right.data<d_scalar, float>() == -1.0f)
        {
            return std::make_shared<d_array>();
        }
        return zero_vector();
    }

    // = = = = = Object queries = = = = =

    // nearObjects/nearEntities right side: radius or [types, radius].
    bool near_arguments(runtime& runtime, value::cref right, std::vector<std::string>& types, float& radius)
    {
        if (right.is<t_scalar>())
        {
            radius = right.data<d_scalar, float>();
            return true;
        }
        auto arr = right.data<d_array>();
        if (arr->size() != 2)
        {
            runtime.__logmsg(err::ExpectedArraySizeMissmatch(diag(runtime), 2, arr->size()));
            return false;
        }
        auto filter = type_filter_of(runtime, arr->at(0), 0);
        if (!filter) { return false; }
        if (!arr->at(1).is<t_scalar>())
        {
            runtime.__logmsg(err::ExpectedArrayTypeMissmatch(diag(runtime), 1, t_scalar(), arr->at(1).type()));
            return false;
        }
        types = *filter;
        radius = arr->at(1).data<d_scalar, float>();
        return true;
    }
    value near_query(runtime& runtime, value::cref left, value::cref right, bool entities_only)
    {
        auto center = position_or_object(runtime, left);
        std::vector<std::string> types;
        float radius = 0;
        if (!center || !near_arguments(runtime, right, types, radius))
        {
            return std::make_shared<d_array>();
        }
        std::vector<std::pair<float, std::shared_ptr<object>>> found;
        for (auto& obj : all_objects(runtime))
        {
            // nearEntities: alive units and vehicles only, crew is reported
            // through its vehicle. Its search area is a circle, nearObjects'
            // a sphere.
            if (entities_only && (!obj->alive() || is_crew(*obj))) { continue; }
            auto distance = entities_only ? obj->distance2d(*center) : obj->distance3d(*center);
            if (distance > radius) { continue; }
            if (!object_kind_of_any(runtime, *obj, types)) { continue; }
            found.emplace_back(distance, obj);
        }
        std::stable_sort(found.begin(), found.end(), [](const auto& l, const auto& r) { return l.first < r.first; });
        std::vector<std::shared_ptr<object>> objects;
        for (auto& it : found) { objects.push_back(it.second); }
        return objects_to_value(objects);
    }
    value nearobjects_any_any(runtime& runtime, value::cref left, value::cref right)
    {
        return near_query(runtime, left, right, false);
    }
    value nearentities_any_any(runtime& runtime, value::cref left, value::cref right)
    {
        return near_query(runtime, left, right, true);
    }
    value entities_impl(runtime& runtime, const std::vector<std::string>& include, const std::vector<std::string>& exclude, bool include_crew, bool exclude_dead)
    {
        std::vector<std::shared_ptr<object>> objects;
        for (auto& obj : all_objects(runtime))
        {
            if (!include_crew && is_crew(*obj)) { continue; }
            if (exclude_dead && !obj->alive()) { continue; }
            if (!object_kind_of_any(runtime, *obj, include)) { continue; }
            if (!exclude.empty() && std::any_of(exclude.begin(), exclude.end(), [&](const std::string& type) { return object_kind_of(runtime, *obj, type); }))
            {
                continue;
            }
            objects.push_back(obj);
        }
        return objects_to_value(objects);
    }
    value entities_string(runtime& runtime, value::cref right)
    {
        auto type = right.data<d_string, std::string>();
        std::vector<std::string> include;
        if (!type.empty()) { include.push_back(type); }
        return entities_impl(runtime, include, {}, false, false);
    }
    value entities_array(runtime& runtime, value::cref right)
    {
        // [includeTypes, excludeTypes, includeCrew, excludeDead]
        auto arr = right.data<d_array>();
        if (!arr->check_type(runtime, std::array<sqf::runtime::type, 4>{ t_array(), t_array(), t_boolean(), t_boolean() }, 0))
        {
            return std::make_shared<d_array>();
        }
        std::vector<std::string> include, exclude;
        if (arr->size() > 0)
        {
            auto filter = type_filter_of(runtime, arr->at(0), 0);
            if (!filter) { return std::make_shared<d_array>(); }
            include = *filter;
        }
        if (arr->size() > 1)
        {
            auto filter = type_filter_of(runtime, arr->at(1), 1);
            if (!filter) { return std::make_shared<d_array>(); }
            exclude = *filter;
        }
        auto include_crew = arr->size() > 2 && arr->at(2).data<d_boolean, bool>();
        auto exclude_dead = arr->size() > 3 && arr->at(3).data<d_boolean, bool>();
        return entities_impl(runtime, include, exclude, include_crew, exclude_dead);
    }
    value vehicles_(runtime& runtime)
    {
        std::vector<std::shared_ptr<object>> objects;
        for (auto& obj : all_objects(runtime))
        {
            if (!is_man(runtime, *obj)) { objects.push_back(obj); }
        }
        return objects_to_value(objects);
    }
    value attachedobjects_object(runtime& runtime, value::cref right)
    {
        auto parent = object_of(runtime, right, false);
        std::vector<std::shared_ptr<object>> objects;
        if (parent)
        {
            for (auto& obj : all_objects(runtime))
            {
                auto attached = obj->attached_to();
                if (attached && !attached->is_null() && attached->value() == parent)
                {
                    objects.push_back(obj);
                }
            }
        }
        return objects_to_value(objects);
    }
    value detach_object(runtime& runtime, value::cref right)
    {
        auto obj = object_of(runtime, right);
        if (obj) { obj->detach(); }
        return {};
    }
    value getspeed_object_string(runtime& runtime, value::cref left, value::cref right)
    {
        auto obj = object_of(runtime, left, false);
        if (!obj) { return 0.0f; }
        // No AI driving model: speeds derive from the class' config maxSpeed
        // (km/h) when it is known, otherwise from a typical running man /
        // car top speed, scaled per speed mode.
        float top = is_man(runtime, *obj) ? 24.0f : 100.0f;
        auto nav = obj->config().navigate(runtime.confighost());
        if (!nav.empty())
        {
            auto max_speed = nav / "maxSpeed";
            if (!max_speed.empty() && max_speed->value.is<t_scalar>() && max_speed->value.data<d_scalar, float>() > 0.0f)
            {
                top = max_speed->value.data<d_scalar, float>();
            }
        }
        auto mode = right.data<d_string, std::string>();
        if (iequals(mode, "FAST") || iequals(mode, "FULL") || iequals(mode, "AUTO")) { return top; }
        if (iequals(mode, "NORMAL")) { return top * 0.5f; }
        if (iequals(mode, "LIMITED")) { return top * 0.33f; }
        if (iequals(mode, "SLOW")) { return top * 0.2f; }
        return 0.0f;
    }
    value calculatepath_array(runtime& runtime, value::cref right)
    {
        // [type, behaviour, from, to]. There is no road/path network to plan
        // on, so this only creates the agent Arma would return, standing at
        // `from`; its "PathCalculated" event never fires.
        auto arr = right.data<d_array>();
        if (!arr->check_type(runtime, std::array<sqf::runtime::type, 4>{ t_string(), t_string(), t_array(), t_array() }))
        {
            return value(std::make_shared<d_object>());
        }
        auto from = position_of(runtime, arr->at(2));
        if (!from || !position_of(runtime, arr->at(3)))
        {
            return value(std::make_shared<d_object>());
        }
        auto agent = object::create(runtime, {}, false);
        agent->position(*from);
        return value(std::make_shared<d_object>(agent));
    }

    // = = = = = Map grid and polygons = = = = =

    value mapgridposition_any(runtime& runtime, value::cref right)
    {
        auto pos = position_or_object(runtime, right);
        if (!pos) { return std::string(""); }
        // Six digit (100 m) grid: zero padded easting then northing.
        auto cell = [](float coordinate) {
            auto c = static_cast<int>(std::floor(coordinate / 100.0f));
            return std::clamp(c, 0, 999);
        };
        char buffer[8];
        std::snprintf(buffer, sizeof(buffer), "%03d%03d", cell(pos->x), cell(pos->y));
        return std::string(buffer);
    }
    value inpolygon_array_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto point = position_of(runtime, left);
        auto polygon = right.data<d_array>();
        if (!point) { return false; }
        std::vector<vec3> vertices;
        for (size_t i = 0; i < polygon->size(); ++i)
        {
            if (!polygon->at(i).is<t_array>())
            {
                runtime.__logmsg(err::ExpectedArrayTypeMissmatch(diag(runtime), i, t_array(), polygon->at(i).type()));
                return false;
            }
            auto vertex = position_of(runtime, polygon->at(i));
            if (!vertex) { return false; }
            vertices.push_back(*vertex);
        }
        // Even-odd ray casting in 2D.
        bool inside = false;
        for (size_t i = 0, j = vertices.size() - 1; i < vertices.size(); j = i++)
        {
            auto& a = vertices[i];
            auto& b = vertices[j];
            if ((a.y > point->y) != (b.y > point->y) &&
                point->x < (b.x - a.x) * (point->y - a.y) / (b.y - a.y) + a.x)
            {
                inside = !inside;
            }
        }
        return inside;
    }

    // = = = = = Locations = = = = =
    // Only scripted locations (createLocation) exist - no world location
    // database is loaded - see d_location.h.

    std::shared_ptr<location> location_of(runtime& runtime, value::cref val, bool report = true)
    {
        auto loc = val.data<d_location>();
        if (loc->is_null())
        {
            if (report)
            {
                runtime.__logmsg(err::ExpectedNonNullValueWeak(diag(runtime)));
            }
            return {};
        }
        return loc->value();
    }
    value size_location(runtime& runtime, value::cref right)
    {
        auto loc = location_of(runtime, right, false);
        auto arr = std::make_shared<d_array>();
        arr->push_back(loc ? loc->size_a() : 0.0f);
        arr->push_back(loc ? loc->size_b() : 0.0f);
        return value(arr);
    }
    value setsize_location_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto loc = location_of(runtime, left);
        auto arr = right.data<d_array>();
        if (!loc || !arr->check_type(runtime, t_scalar(), 2)) { return {}; }
        loc->size(arr->at(0).data<d_scalar, float>(), arr->at(1).data<d_scalar, float>());
        return {};
    }
    value locationposition_location(runtime& runtime, value::cref right)
    {
        auto loc = location_of(runtime, right, false);
        if (!loc) { return zero_vector(); }
        return to_value(loc->position());
    }
    value setposition_location_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto loc = location_of(runtime, left);
        auto pos = position_of(runtime, right);
        if (!loc || !pos) { return {}; }
        loc->position(*pos);
        return {};
    }
    value direction_location(runtime& runtime, value::cref right)
    {
        auto loc = location_of(runtime, right, false);
        return loc ? loc->direction() : 0.0f;
    }
    value setdirection_location_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        auto loc = location_of(runtime, left);
        if (loc) { loc->direction(right.data<d_scalar, float>()); }
        return {};
    }
    value text_location(runtime& runtime, value::cref right)
    {
        auto loc = location_of(runtime, right, false);
        return loc ? std::string(loc->text()) : std::string("");
    }
    value settext_location_string(runtime& runtime, value::cref left, value::cref right)
    {
        auto loc = location_of(runtime, left);
        if (loc) { loc->text(right.data<d_string, std::string>()); }
        return {};
    }
    value settype_location_string(runtime& runtime, value::cref left, value::cref right)
    {
        auto loc = location_of(runtime, left);
        if (loc) { loc->type(right.data<d_string, std::string>()); }
        return {};
    }
    value classname_location(runtime& runtime, value::cref right)
    {
        // The class name comes from the world's CfgWorlds Names entry a map
        // location was created from; scripted locations have none.
        return std::string("");
    }
    std::vector<std::pair<float, std::shared_ptr<location>>> locations_near(runtime& runtime, vec3 center, const std::vector<std::string>& types, std::optional<float> radius)
    {
        std::vector<std::pair<float, std::shared_ptr<location>>> found;
        for (auto& loc : runtime.storage<location::location_storage>())
        {
            if (!types.empty() && std::none_of(types.begin(), types.end(), [&](const std::string& type) { return iequals(type, loc->type()); }))
            {
                continue;
            }
            auto distance = distance2d(loc->position(), center);
            if (radius.has_value() && distance > *radius) { continue; }
            found.emplace_back(distance, loc);
        }
        return found;
    }
    value nearestlocations_array(runtime& runtime, value::cref right)
    {
        // [position, [types], radius, sortPosition]
        auto arr = right.data<d_array>();
        auto result = std::make_shared<d_array>();
        if (arr->size() < 3)
        {
            runtime.__logmsg(err::ExpectedMinimumArraySizeMissmatch(diag(runtime), 3, arr->size()));
            return value(result);
        }
        auto center = position_or_object(runtime, arr->at(0));
        auto types = type_filter_of(runtime, arr->at(1), 1);
        if (!center || !types) { return value(result); }
        if (!arr->at(2).is<t_scalar>())
        {
            runtime.__logmsg(err::ExpectedArrayTypeMissmatch(diag(runtime), 2, t_scalar(), arr->at(2).type()));
            return value(result);
        }
        auto sort_from = *center;
        if (arr->size() > 3)
        {
            auto sort_pos = position_or_object(runtime, arr->at(3));
            if (!sort_pos) { return value(result); }
            sort_from = *sort_pos;
        }
        auto found = locations_near(runtime, *center, *types, arr->at(2).data<d_scalar, float>());
        for (auto& it : found) { it.first = distance2d(it.second->position(), sort_from); }
        std::stable_sort(found.begin(), found.end(), [](const auto& l, const auto& r) { return l.first < r.first; });
        for (auto& it : found) { result->push_back(value(std::make_shared<d_location>(it.second))); }
        return value(result);
    }
    value nearestlocation_array(runtime& runtime, value::cref right)
    {
        // [position, type]: the nearest location of the type, anywhere.
        auto arr = right.data<d_array>();
        if (!arr->check_type(runtime, std::array<sqf::runtime::type, 2>{ t_array(), t_string() }))
        {
            return value(std::make_shared<d_location>());
        }
        auto center = position_of(runtime, arr->at(0));
        if (!center) { return value(std::make_shared<d_location>()); }
        std::vector<std::string> types;
        auto type = arr->at(1).data<d_string, std::string>();
        if (!type.empty()) { types.push_back(type); }
        auto found = locations_near(runtime, *center, types, {});
        auto nearest = std::min_element(found.begin(), found.end(), [](const auto& l, const auto& r) { return l.first < r.first; });
        if (nearest == found.end()) { return value(std::make_shared<d_location>()); }
        return value(std::make_shared<d_location>(nearest->second));
    }
}

void sqf::operators::ops_world(::sqf::runtime::runtime& runtime)
{
    using namespace sqf::runtime::sqfop;

    // Control flow
    runtime.register_sqfop(nular("continue", "Skips the rest of the current iteration of the innermost loop (for, forEach, while, count, select, findIf, apply, ...) and continues with the next one. Inside count/select/findIf the skipped iteration counts as false.", continue_));
    runtime.register_sqfop(unary("continueWith", t_any(), "Skips the rest of the current iteration of the innermost loop and makes the given value the result of that iteration (e.g. the element apply collects, or the condition count/select/findIf test).", continuewith_any));
    runtime.register_sqfop(unary("breakTo", t_string(), "Breaks out of all scopes nested inside the scope named via scopeName and continues execution in that named scope, right after the statement that entered the inner scopes.", breakto_string));

    // Orientation
    runtime.register_sqfop(unary("vectorDir", t_object(), "Returns the object's direction vector (model y axis) in world space. Kept consistent with getDir/setDir.", vectordir_object));
    runtime.register_sqfop(unary("vectorDirVisual", t_object(), "Returns the object's direction vector in render time scope. Nothing is rendered in this headless engine, so this is vectorDir.", vectordir_object));
    runtime.register_sqfop(unary("vectorUp", t_object(), "Returns the object's up vector (model z axis) in world space.", vectorup_object));
    runtime.register_sqfop(unary("vectorUpVisual", t_object(), "Returns the object's up vector in render time scope. Nothing is rendered in this headless engine, so this is vectorUp.", vectorup_object));
    runtime.register_sqfop(unary("getDirVisual", t_object(), "Returns the object's heading in render time scope. Nothing is rendered in this headless engine, so this is getDir.", getdirvisual_object));
    runtime.register_sqfop(binary(4, "setVectorDir", t_object(), t_array(), "Sets the object's direction vector; the up vector is kept as far as it stays perpendicular. Also updates getDir.", setvectordir_object_array));
    runtime.register_sqfop(binary(4, "setVectorUp", t_object(), t_array(), "Sets the object's up vector; the direction is kept as far as it stays perpendicular.", setvectorup_object_array));
    runtime.register_sqfop(binary(4, "setVectorDirAndUp", t_object(), t_array(), "Sets the object's direction and up vector, [vectorDir, vectorUp]. If they are not perpendicular the direction wins and the up vector is adjusted.", setvectordirandup_object_array));

    // Model <-> world transforms
    runtime.register_sqfop(binary(4, "modelToWorld", t_object(), t_array(), "Converts a position from the object's model space (x right, y forward, z up) to world space (AGL).", modeltoworld_object_array));
    runtime.register_sqfop(binary(4, "modelToWorldVisual", t_object(), t_array(), "Converts a position from model space to world space (AGL) in render time scope. Nothing is rendered in this headless engine, so this is modelToWorld.", modeltoworld_object_array));
    runtime.register_sqfop(binary(4, "modelToWorldWorld", t_object(), t_array(), "Converts a position from model space to world space (ASL). The flat headless world has terrain height 0, so ASL equals AGL.", modeltoworld_object_array));
    runtime.register_sqfop(binary(4, "modelToWorldVisualWorld", t_object(), t_array(), "Converts a position from model space to world space (ASL) in render time scope. Same as modelToWorldWorld in this headless engine.", modeltoworld_object_array));
    runtime.register_sqfop(binary(4, "worldToModel", t_object(), t_array(), "Converts a world (AGL) position to the object's model space.", worldtomodel_object_array));
    runtime.register_sqfop(binary(4, "worldToModelVisual", t_object(), t_array(), "Converts a world (AGL) position to the object's model space in render time scope. Same as worldToModel in this headless engine.", worldtomodel_object_array));
    runtime.register_sqfop(binary(4, "vectorModelToWorld", t_object(), t_array(), "Rotates a vector from the object's model space to world space.", vectormodeltoworld_object_array));
    runtime.register_sqfop(binary(4, "vectorModelToWorldVisual", t_object(), t_array(), "Rotates a vector from model space to world space in render time scope. Same as vectorModelToWorld in this headless engine.", vectormodeltoworld_object_array));
    runtime.register_sqfop(binary(4, "vectorWorldToModel", t_object(), t_array(), "Rotates a vector from world space to the object's model space.", vectorworldtomodel_object_array));
    runtime.register_sqfop(binary(4, "vectorWorldToModelVisual", t_object(), t_array(), "Rotates a vector from world space to model space in render time scope. Same as vectorWorldToModel in this headless engine.", vectorworldtomodel_object_array));
    runtime.register_sqfop(unary("velocityModelSpace", t_object(), "Returns the object's velocity in its model space (m/s).", velocitymodelspace_object));
    runtime.register_sqfop(binary(4, "setVelocityModelSpace", t_object(), t_array(), "Sets the object's velocity given in its model space (m/s). No physics moves the object in this headless engine; velocity reads it back.", setvelocitymodelspace_object_array));
    runtime.register_sqfop(unary("speed", t_object(), "Returns the object's speed in km/h along its forward axis (negative when moving backwards).", speed_object));

    // Positions
    runtime.register_sqfop(unary("getPosASL", t_object(), "Returns the object position in format PositionASL. No terrain is loaded in this headless engine (the ground is at height 0), so ASL equals ATL/AGL.", getposasl_object));
    runtime.register_sqfop(unary("getPosASLVisual", t_object(), "Returns the object position (ASL) in render time scope. Same as getPosASL in this headless engine.", getposasl_object));
    runtime.register_sqfop(unary("getPosASLW", t_object(), "Returns the object position ASL relative to the wave surface. There is no water in this headless engine, so this is getPosASL.", getposasl_object));
    runtime.register_sqfop(unary("getPosATLVisual", t_object(), "Returns the object position (ATL) in render time scope. Same as getPosATL in this headless engine.", getposasl_object));
    runtime.register_sqfop(unary("getPosVisual", t_object(), "Returns the object position (AGLS) in render time scope. Same as getPos in this headless engine.", getposasl_object));
    runtime.register_sqfop(unary("visiblePosition", t_object(), "Returns the object position (AGLS) in render time scope. Same as getPos in this headless engine.", getposasl_object));
    runtime.register_sqfop(unary("visiblePositionASL", t_object(), "Returns the object position (ASL) in render time scope. Same as getPosASL in this headless engine.", getposasl_object));
    runtime.register_sqfop(unary("getPosWorld", t_object(), "Returns the position of the object's model centre (ASL). Without models the centre is the object's position, so this equals getPosASL here.", getposasl_object));
    runtime.register_sqfop(unary("getPosWorldVisual", t_object(), "Returns the position of the object's model centre (ASL) in render time scope. Same as getPosWorld in this headless engine.", getposasl_object));
    runtime.register_sqfop(binary(4, "setPosASL", t_object(), t_array(), "Sets the object position in format PositionASL. The ground is at height 0 here, so this is setPos.", setposasl_object_array));
    runtime.register_sqfop(binary(4, "setPosASLW", t_object(), t_array(), "Sets the object position ASL relative to the wave surface. There is no water in this headless engine, so this is setPosASL.", setposasl_object_array));
    runtime.register_sqfop(binary(4, "setPosWorld", t_object(), t_array(), "Sets the position of the object's model centre (ASL). Without models the centre is the object's position, so this is setPosASL.", setposasl_object_array));
    runtime.register_sqfop(unary("ASLToAGL", t_array(), "Converts a position from PositionASL to PositionAGL. The headless ground is flat at height 0, so the position is returned unchanged.", position_identity_array));
    runtime.register_sqfop(unary("AGLToASL", t_array(), "Converts a position from PositionAGL to PositionASL. The headless ground is flat at height 0, so the position is returned unchanged.", position_identity_array));
    runtime.register_sqfop(unary("ASLToATL", t_array(), "Converts a position from PositionASL to PositionATL. The headless ground is flat at height 0, so the position is returned unchanged.", position_identity_array));
    runtime.register_sqfop(unary("ATLToASL", t_array(), "Converts a position from PositionATL to PositionASL. The headless ground is flat at height 0, so the position is returned unchanged.", position_identity_array));
    runtime.register_sqfop(binary(4, "getPos", t_object(), t_array(), "origin getPos [distance, heading]: the position (AGL, on the ground) at the given distance and compass heading from the object.", getpos_any_array));
    runtime.register_sqfop(binary(4, "getPos", t_array(), t_array(), "origin getPos [distance, heading]: the position (AGL, on the ground) at the given distance and compass heading from the position.", getpos_any_array));
    runtime.register_sqfop(binary(4, "getRelPos", t_object(), t_array(), "object getRelPos [distance, direction]: the position (AGL, on the ground) at the given distance and direction relative to where the object faces.", getrelpos_object_array));
    runtime.register_sqfop(binary(4, "getRelDir", t_object(), t_object(), "Returns the direction (0-360) to the other object relative to where the object faces.", getreldir_object_any));
    runtime.register_sqfop(binary(4, "getRelDir", t_object(), t_array(), "Returns the direction (0-360) to the position relative to where the object faces.", getreldir_object_any));
    runtime.register_sqfop(unary("eyePos", t_object(), "Returns the position (ASL) of the object's eyes: 1.6 m above a man's position, the bounding box centre height (1 m) for other objects.", eyepos_object));
    runtime.register_sqfop(unary("aimPos", t_object(), "Returns the position (ASL) others aim at on the object: its (approximated) bounding centre.", aimpos_object));
    runtime.register_sqfop(unary("eyeDirection", t_object(), "Returns the direction the unit's eyes look at. No head animation runs in this headless engine, so this is vectorDir.", eyedirection_object));
    runtime.register_sqfop(unary("getCameraViewDirection", t_object(), "Returns the object's camera view direction. No camera runs in this headless engine; a unit's view follows its vectorDir.", getcameraviewdirection_object));
    runtime.register_sqfop(unary("positionCameraToWorld", t_array(), "Converts a camera space position (x right, y up, z forward) to world space (AGL). The headless camera is fixed at the player's eyes looking where the player faces (at the origin facing north without a player).", positioncameratoworld_array));
    runtime.register_sqfop(unary("isTouchingGround", t_object(), "Returns true if the object rests on the ground. With the ground flat at height 0 and no physics, this is the object (not mounted in a vehicle) being within 5 cm of height 0.", istouchingground_object));
    runtime.register_sqfop(unary("getCenterOfMass", t_object(), "Returns the object's centre of mass in model space. No PhysX mass data is loaded in this headless engine, so this is the model origin [0,0,0].", getcenterofmass_object));
    runtime.register_sqfop(binary(4, "selectionPosition", t_object(), t_string(), "Returns the model space position of a named selection. No models are loaded in this headless engine, so every selection is missing and [0,0,0] is returned, as Arma does for a missing one.", selectionposition_object_any));
    runtime.register_sqfop(binary(4, "selectionPosition", t_object(), t_array(), "Returns the model space position of a named selection, [name, LOD, ...]. No models are loaded in this headless engine, so [0,0,0] is returned, as Arma does for a missing selection.", selectionposition_object_any));
    runtime.register_sqfop(unary("boundingBox", t_object(), "Returns [min, max, boundingSphereDiameter] of the object's box in model space. No 3D models are loaded in this headless engine; this is the same approximation as boundingBoxReal.", boundingbox_object));
    runtime.register_sqfop(binary(4, "boundingBoxReal", t_scalar(), t_object(), "clippingType boundingBoxReal object: [min, max, boundingSphereDiameter] for the given LOD clipping type. No 3D models are loaded in this headless engine, so every clipping type gives the boundingBoxReal approximation.", boundingboxreal_scalar_object));
    runtime.register_sqfop(unary("sizeOf", t_string(), "Returns the diameter of the bounding sphere of the given CfgVehicles class, or 0 for an unknown class. No 3D models are loaded in this headless engine; this uses the boundingBoxReal approximation (man or vehicle box).", sizeof_string));

    // Terrain, water, roads, intersections
    runtime.register_sqfop(unary("getTerrainHeightASL", t_array(), "Returns the terrain height ASL at the position. The headless ground is flat at height 0.", getterrainheightasl_array));
    runtime.register_sqfop(unary("getTerrainHeight", t_array(), "Returns the terrain height at the position. The headless ground is flat at height 0.", getterrainheightasl_array));
    runtime.register_sqfop(unary("surfaceNormal", t_array(), "Returns the terrain surface normal at the position. The headless ground is flat, so this is [0,0,1].", surfacenormal_array));
    runtime.register_sqfop(unary("surfaceIsWater", t_array(), "Returns whether the position is in water. The headless world has no water, so this is false.", false_array));
    runtime.register_sqfop(unary("isOnRoad", t_array(), "Returns whether the position is on a road. No road network is modeled in this headless engine, so this is false.", false_array));
    runtime.register_sqfop(unary("isOnRoad", t_object(), "Returns whether the object is on a road. No road network is modeled in this headless engine, so this is false.", false_object));
    runtime.register_sqfop(unary("roadsConnectedTo", t_object(), "Returns the roads connected to the given road. No road network is modeled in this headless engine, so this is an empty array.", emptyarray_any));
    runtime.register_sqfop(unary("roadsConnectedTo", t_array(), "[road, includeAll] form of roadsConnectedTo. No road network is modeled in this headless engine, so this is an empty array.", emptyarray_any));
    runtime.register_sqfop(unary("roadAt", t_array(), "Returns the road at the position. No road network is modeled in this headless engine, so this is objNull.", objnull_any));
    runtime.register_sqfop(unary("roadAt", t_object(), "Returns the road under the object. No road network is modeled in this headless engine, so this is objNull.", objnull_any));
    runtime.register_sqfop(unary("nearestBuilding", t_object(), "Returns the nearest building. No terrain buildings are loaded in this headless engine, so this is objNull.", objnull_any));
    runtime.register_sqfop(unary("nearestBuilding", t_array(), "Returns the nearest building. No terrain buildings are loaded in this headless engine, so this is objNull.", objnull_any));
    runtime.register_sqfop(unary("nearestTerrainObjects", t_array(), "Returns terrain objects near a position. No terrain objects are loaded in this headless engine, so this is an empty array.", emptyarray_any));
    runtime.register_sqfop(binary(4, "buildingPos", t_object(), t_scalar(), "Returns the given building position. No building models are loaded in this headless engine, so no building has any: [] for -1, [0,0,0] (as for a missing index) otherwise.", buildingpos_object_scalar));
    runtime.register_sqfop(unary("lineIntersectsSurfaces", t_array(), "Returns the surfaces a line (ASL) intersects, [[intersectPosASL, surfaceNormal, intersectObj, parentObject], ...]. Only the flat ground at height 0 has geometry in this headless engine.", lineintersectssurfaces_array));
    runtime.register_sqfop(unary("lineIntersectsObjs", t_array(), "Returns the objects a line intersects. No object geometry is loaded in this headless engine, so this is an empty array.", lineintersectsobjs_array));
    runtime.register_sqfop(unary("lineIntersectsWith", t_array(), "Returns the objects a line intersects. No object geometry is loaded in this headless engine, so this is an empty array.", lineintersectsobjs_array));
    runtime.register_sqfop(unary("lineIntersects", t_array(), "Checks whether a line intersects an object. No object geometry is loaded in this headless engine, so this is false.", lineintersects_array));
    runtime.register_sqfop(unary("terrainIntersect", t_array(), "Checks whether a line (AGL) intersects the terrain: the flat ground at height 0 in this headless engine.", terrainintersect_array));
    runtime.register_sqfop(unary("terrainIntersectASL", t_array(), "Checks whether a line (ASL) intersects the terrain: the flat ground at height 0 in this headless engine.", terrainintersect_array));
    runtime.register_sqfop(unary("terrainIntersectAtASL", t_array(), "Returns where a line (ASL) first intersects the terrain (the flat ground at height 0 here), or [0,0,0].", terrainintersectatasl_array));
    runtime.register_sqfop(binary(4, "intersect", t_array(), t_array(), "[object, LOD] intersect [begin, end]: the named selections the line passes through. No models are loaded in this headless engine, so this is an empty array.", intersect_array_array));
    runtime.register_sqfop(binary(4, "checkVisibility", t_array(), t_array(), "[ignore, LOD, ignore2] checkVisibility [begin, end]: visibility 0..1 along the line. Only the flat ground at height 0 can block the view in this headless engine.", checkvisibility_array_array));

    // Object queries
    runtime.register_sqfop(binary(4, "nearObjects", t_object(), t_scalar(), "Returns the objects within the radius (3D) of the object, nearest first.", nearobjects_any_any));
    runtime.register_sqfop(binary(4, "nearObjects", t_array(), t_scalar(), "Returns the objects within the radius (3D) of the position, nearest first.", nearobjects_any_any));
    runtime.register_sqfop(binary(4, "nearObjects", t_object(), t_array(), "Returns the objects of the type (isKindOf) within the radius (3D) of the object, [type, radius], nearest first.", nearobjects_any_any));
    runtime.register_sqfop(binary(4, "nearObjects", t_array(), t_array(), "Returns the objects of the type (isKindOf) within the radius (3D) of the position, [type, radius], nearest first.", nearobjects_any_any));
    runtime.register_sqfop(binary(4, "nearEntities", t_object(), t_scalar(), "Returns the alive entities (crew is reported through its vehicle) within the radius (2D) of the object, nearest first.", nearentities_any_any));
    runtime.register_sqfop(binary(4, "nearEntities", t_array(), t_scalar(), "Returns the alive entities within the radius (2D) of the position, nearest first.", nearentities_any_any));
    runtime.register_sqfop(binary(4, "nearEntities", t_object(), t_array(), "Returns the alive entities of the type(s) within the radius (2D) of the object, [type or [types], radius], nearest first.", nearentities_any_any));
    runtime.register_sqfop(binary(4, "nearEntities", t_array(), t_array(), "Returns the alive entities of the type(s) within the radius (2D) of the position, [type or [types], radius], nearest first.", nearentities_any_any));
    runtime.register_sqfop(unary("entities", t_string(), "Returns all entities of the type (isKindOf, \"\" for all), dead ones included, crew excluded.", entities_string));
    runtime.register_sqfop(unary("entities", t_array(), "Returns all entities matching [includeTypes, excludeTypes, includeCrew, excludeDead].", entities_array));
    runtime.register_sqfop(nular("vehicles", "Returns all vehicles (every object that is not a man).", vehicles_));
    runtime.register_sqfop(unary("attachedObjects", t_object(), "Returns the objects attached to the object via attachTo.", attachedobjects_object));
    runtime.register_sqfop(unary("detach", t_object(), "Detaches an object attached via attachTo.", detach_object));
    runtime.register_sqfop(binary(4, "getSpeed", t_object(), t_string(), "Returns the speed (km/h) the object moves at in the given speed mode. No AI driving model exists in this headless engine: FAST/AUTO is the class' config maxSpeed (24 for men, 100 for vehicles without one), NORMAL half of it, LIMITED a third, SLOW a fifth.", getspeed_object_string));
    runtime.register_sqfop(unary("calculatePath", t_array(), "[type, behaviour, from, to]: returns the agent that calculates the path. There is no path network in this headless engine, so the agent is created at `from` and its PathCalculated event never fires.", calculatepath_array));

    // Map grid and polygons
    runtime.register_sqfop(unary("mapGridPosition", t_array(), "Returns the 6 digit (100 m) map grid of the position, e.g. [1234,5678] -> \"012056\".", mapgridposition_any));
    runtime.register_sqfop(unary("mapGridPosition", t_object(), "Returns the 6 digit (100 m) map grid of the object's position.", mapgridposition_any));
    runtime.register_sqfop(binary(4, "inPolygon", t_array(), t_array(), "Checks whether the position is inside the 2D polygon [[x,y,z], ...].", inpolygon_array_array));

    // Locations
    runtime.register_sqfop(unary("size", t_location(), "Returns the location's size, [a, b].", size_location));
    runtime.register_sqfop(binary(4, "setSize", t_location(), t_array(), "Sets the location's size, [a, b].", setsize_location_array));
    runtime.register_sqfop(unary("locationPosition", t_location(), "Returns the location's position.", locationposition_location));
    runtime.register_sqfop(binary(4, "setPosition", t_location(), t_array(), "Sets the location's position.", setposition_location_array));
    runtime.register_sqfop(unary("direction", t_location(), "Returns the location's direction.", direction_location));
    runtime.register_sqfop(binary(4, "setDirection", t_location(), t_scalar(), "Sets the location's direction.", setdirection_location_scalar));
    runtime.register_sqfop(unary("text", t_location(), "Returns the location's text.", text_location));
    runtime.register_sqfop(binary(4, "setText", t_location(), t_string(), "Sets the location's text.", settext_location_string));
    runtime.register_sqfop(binary(4, "setType", t_location(), t_string(), "Sets the location's type.", settype_location_string));
    runtime.register_sqfop(unary("className", t_location(), "Returns the location's CfgWorlds class name. Only scripted locations exist in this headless engine and they have none, so this is \"\".", classname_location));
    runtime.register_sqfop(unary("nearestLocations", t_array(), "[position, [types], radius, sortPosition]: the locations of the types (all for []) within the radius (2D), nearest to sortPosition (default: position) first. Only scripted locations (createLocation) exist in this headless engine.", nearestlocations_array));
    runtime.register_sqfop(unary("nearestLocation", t_array(), "[position, type]: the nearest location of the type (any for \"\"), or locationNull. Only scripted locations (createLocation) exist in this headless engine.", nearestlocation_array));
}

bool sqf::operators::world::is_kind_of(::sqf::runtime::runtime& runtime, const ::sqf::types::object& obj, std::string_view type)
{
    return object_kind_of(runtime, obj, type);
}

void sqf::operators::world::reset_orientation(::sqf::runtime::runtime& runtime, const ::sqf::types::object& obj)
{
    runtime.storage<world_storage>().orientations.erase(obj.netid());
}
