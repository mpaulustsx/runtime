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
#include "d_config.h"
#include "ops_hashmap.h"
#include "ops_markers.h"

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
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <chrono>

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

    // `break` pops every frame stacked on top of the innermost loop body,
    // then the loop body frame itself, so its exit behavior never runs again
    // and execution resumes right after the loop statement. The value
    // returned here lands on the value stack of the frame that started the
    // loop and becomes the loop's result (see behavior::break_value).
    value break_(runtime& runtime)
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
            runtime.__logmsg(err::WarningMessage(context.current_frame().diag_info_from_position(), "break", "Not inside of a loop, ignored."));
            return {};
        }
        for (size_t i = 0; i < frames_above; ++i)
        {
            pop_frame_clean(runtime);
        }
        auto result = context.current_frame().exit_behavior()->break_value();
        pop_frame_clean(runtime);
        return result;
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
        // flyInHeight per object netid (the config's flyInHeight until set).
        std::unordered_map<size_t, float> fly_in_heights;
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
    // Type filter used by nearObjects/nearEntities/entities/isKindOf:
    // isKindOf semantics when the object's class is known to the loaded
    // config. "" and "All" (the root of every CfgVehicles class) match
    // everything.
    //
    // An object whose class is not in the config (no CfgVehicles loaded,
    // or classname checks disabled) matches its own class name and the
    // ancestors every object of its kind shares in Arma's CfgVehicles:
    // a unit (createUnit/createAgent/player) is a CAManBase, Man, Land
    // and AllVehicles; anything else (createVehicle, ...) is taken to be
    // a vehicle, an AllVehicles. Branch classes (Car, Tank, Air, ThingX,
    // House, ...) need the config: guessing them would send scripts down
    // the wrong branch of an `isKindOf "Car"` / `isKindOf "Air"` chain.
    bool object_kind_of(runtime& runtime, const object& obj, std::string_view type)
    {
        if (type.empty() || iequals(type, "All")) { return true; }
        auto conf = obj.config();
        if (!conf.navigate(runtime.confighost()).empty())
        {
            return config_kind_of(runtime, conf, type);
        }
        if (iequals(obj.type_name(), type) || iequals(type, "AllVehicles")) { return true; }
        if (!obj.is_vehicle())
        {
            return iequals(type, "CAManBase") || iequals(type, "Man") || iequals(type, "Land");
        }
        return false;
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
    // No models (and so no LODs or named selections) are loaded.
    value selectionnames_object(runtime& runtime, value::cref right)
    {
        return value(std::make_shared<d_array>());
    }
    value selectionnames_object_any(runtime& runtime, value::cref left, value::cref right)
    {
        return value(std::make_shared<d_array>());
    }

    // = = = = = setVehiclePosition = = = = =
    // The createVehicle placement: the object goes to the given position or,
    // when existing markers are listed, to it or one of the markers picked at
    // random, plus a random offset inside the placement radius. This world is
    // flat and empty, so there is no surface but the ground and no free spot
    // to search for: "NONE" and "CAN_COLLIDE" both put the object on the
    // ground (z = 0, any z given is ignored). "FLY" lifts an air vehicle
    // that has crew to its flyInHeight: the one a script set with the
    // flyInHeight command, otherwise its config's, 50 m without one. An air
    // vehicle is one whose config isKindOf "Air"; without config, one that
    // a script gave a flyInHeight (only aircraft take one in Arma). The
    // heading is kept and pitch and bank are reset, which is what scripts
    // rely on to unflip a vehicle.
    std::optional<float> config_number(runtime& runtime, const object& obj, const std::string& key)
    {
        auto nav = obj.config().navigate(runtime.confighost());
        if (nav.empty()) { return {}; }
        auto entry = nav / key;
        if (entry.empty()) { return {}; }
        if (auto scalar = entry->value.data_try<d_scalar>()) { return scalar->value(); }
        return {};
    }
    bool has_crew(runtime& runtime, const std::shared_ptr<object>& vehicle)
    {
        auto& storage = runtime.storage<object::object_storage>();
        return std::any_of(storage.begin(), storage.end(), [&](const std::shared_ptr<object>& obj) {
            auto parent = obj->parent_object();
            return parent && !parent->is_null() && parent->value() == vehicle;
        });
    }
    float random_unit() { return static_cast<float>(std::rand()) / (static_cast<float>(RAND_MAX) + 1.0f); }
    value setvehicleposition_object_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto obj = object_of(runtime, left);
        if (!obj) { return false; }
        auto arr = right.data<d_array>();
        if (arr->size() < 3 || arr->size() > 4)
        {
            runtime.__logmsg(err::ExpectedArraySizeMissmatch(diag(runtime), 3, 4, arr->size()));
            return false;
        }
        auto pos = position_or_object(runtime, arr->at(0));
        if (!pos) { return false; }
        if (!arr->at(1).is<t_array>())
        {
            runtime.__logmsg(err::ExpectedArrayTypeMissmatch(diag(runtime), 1, t_array(), arr->at(1).type()));
            return false;
        }
        if (!arr->at(2).is<t_scalar>())
        {
            runtime.__logmsg(err::ExpectedArrayTypeMissmatch(diag(runtime), 2, t_scalar(), arr->at(2).type()));
            return false;
        }
        std::string special = "NONE";
        if (arr->size() > 3)
        {
            if (!arr->at(3).is<t_string>())
            {
                runtime.__logmsg(err::ExpectedArrayTypeMissmatch(diag(runtime), 3, t_string(), arr->at(3).type()));
                return false;
            }
            special = arr->at(3).data<d_string, std::string>();
            std::transform(special.begin(), special.end(), special.begin(), [](char c) { return static_cast<char>(std::toupper(static_cast<unsigned char>(c))); });
            if (special.empty()) { special = "NONE"; }
        }

        std::vector<vec3> candidates{ *pos };
        auto markers = arr->at(1).data<d_array>();
        auto& marker_storage = runtime.storage<sqf::operators::markers_storage>();
        for (size_t i = 0; i < markers->size(); ++i)
        {
            if (!markers->at(i).is<t_string>())
            {
                runtime.__logmsg(err::ExpectedSubArrayTypeMissmatch(diag(runtime), std::array<size_t, 2>{ 1, i }, t_string(), markers->at(i).type()));
                return false;
            }
            auto name = markers->at(i).data<d_string, std::string>();
            if (marker_storage.exists(name))
            {
                auto mpos = marker_storage.at(name).get_pos();
                candidates.push_back({ mpos[0], mpos[1], mpos[2] });
            }
        }
        auto target = candidates.size() == 1 ? candidates.front() : candidates[static_cast<size_t>(std::rand()) % candidates.size()];

        auto radius = arr->at(2).data<d_scalar, float>();
        if (radius > 0)
        {
            // Uniform over the disc.
            auto angle = random_unit() * 2.0f * pi;
            auto distance = radius * std::sqrt(random_unit());
            target.x += distance * std::sin(angle);
            target.y += distance * std::cos(angle);
        }
        target.z = 0;
        if (special == "FLY" && has_crew(runtime, obj))
        {
            auto& heights = runtime.storage<world_storage>().fly_in_heights;
            auto set = heights.find(obj->netid());
            auto has_config = !obj->config().navigate(runtime.confighost()).empty();
            if (has_config ? object_kind_of(runtime, *obj, "Air") : set != heights.end())
            {
                target.z = set != heights.end() ? set->second : config_number(runtime, *obj, "flyInHeight").value_or(50.0f);
            }
        }
        obj->position(target);
        sqf::operators::world::reset_orientation(runtime, *obj);
        return true;
    }

    // flyInHeight only steers the AI pilot in Arma. No AI flies here, so
    // the altitude is stored for setVehiclePosition "FLY" to use; the
    // forced flag of the array form changes nothing then.
    value flyinheight_object_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        auto obj = object_of(runtime, left);
        if (!obj) { return {}; }
        auto height = right.data<d_scalar, float>();
        runtime.storage<world_storage>().fly_in_heights[obj->netid()] = std::isfinite(height) ? height : 0.0f;
        return {};
    }
    value flyinheight_object_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto arr = right.data<d_array>();
        if (!arr->check_type(runtime, std::array<sqf::runtime::type, 2>{ t_scalar(), t_boolean() })) { return {}; }
        return flyinheight_object_scalar(runtime, left, arr->at(0));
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
            // Crew is reported through its vehicle: neither command finds
            // units sitting in one. nearEntities: alive units and vehicles
            // only. Its search area is a circle, nearObjects' a sphere.
            if (is_crew(*obj)) { continue; }
            if (entities_only && !obj->alive()) { continue; }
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
    // findEmptyPosition. No models are loaded, so every object takes the
    // footprint of its boundingBox approximation: the circle around its
    // box (half the 2D diagonal). A position is empty when the wanted area
    // (areaRadius, or the vehicleType's own footprint if that is bigger)
    // overlaps no such footprint. Moving objects, crew and game logics are
    // ignored, as are objects outside the world. Candidates are tried on
    // rings around the center, nearest first and clockwise from north,
    // out to maxDistance (so the area found lies within areaRadius +
    // maxDistance); the ring spacing is 1 m, coarser past 50 m so a search
    // never tries more than ~8000 places.
    float footprint_radius(bool is_vehicle)
    {
        auto box = approximate_box(is_vehicle);
        return std::hypot(box.second.x - box.first.x, box.second.y - box.first.y) / 2.0f;
    }
    bool inside_world(vec3 p)
    {
        constexpr float world_size = 15360.0f; // worldSize (ops_object.cpp)
        return p.x >= 0.0f && p.y >= 0.0f && p.x <= world_size && p.y <= world_size;
    }
    value findemptyposition_array_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto empty = []() { return value(std::make_shared<d_array>()); };
        auto center = position_of(runtime, left);
        if (!center) { return empty(); }
        auto arr = right.data<d_array>();
        if (!arr->check_type(runtime, std::array<sqf::runtime::type, 3>{ t_scalar(), t_scalar(), t_string() }, 2)) { return empty(); }
        auto area_radius = std::max(0.0f, arr->at(0).data<d_scalar, float>());
        auto max_distance = std::max(0.0f, arr->at(1).data<d_scalar, float>());
        if (!std::isfinite(area_radius) || !std::isfinite(max_distance)) { return empty(); }
        if (!inside_world(*center)) { return to_value(*center); }
        center->z = 0.0f;

        auto wanted = area_radius;
        auto type = arr->size() > 2 ? arr->at(2).data<d_string, std::string>() : std::string();
        if (!type.empty())
        {
            // A class missing from the config is vehicle-sized, as
            // createVehicle makes it.
            auto cfgvehicles = runtime.confighost().root() / "CfgVehicles";
            auto conf = cfgvehicles.empty() ? cfgvehicles : cfgvehicles / type;
            auto man = !conf.empty() && (config_kind_of(runtime, conf, "CAManBase") || config_kind_of(runtime, conf, "Man"));
            wanted = std::max(wanted, footprint_radius(!man));
        }

        struct obstacle { float x; float y; float reach; };
        std::vector<obstacle> obstacles;
        auto vehicle_reach = footprint_radius(true);
        for (auto& obj : all_objects(runtime))
        {
            if (is_crew(*obj) || vlen(obj->velocity()) > 0.0f || object_kind_of(runtime, *obj, "Logic")) { continue; }
            auto pos = obj->position();
            if (!inside_world(pos)) { continue; }
            auto reach = wanted + footprint_radius(obj->is_vehicle());
            if (std::hypot(pos.x - center->x, pos.y - center->y) > max_distance + wanted + vehicle_reach) { continue; }
            obstacles.push_back({ pos.x, pos.y, reach });
        }
        auto is_empty = [&](float x, float y) {
            return std::none_of(obstacles.begin(), obstacles.end(), [&](const obstacle& o) { return std::hypot(o.x - x, o.y - y) < o.reach; });
        };

        auto step = std::max(1.0f, max_distance / 50.0f);
        std::vector<float> rings;
        for (float d = 0.0f; d <= max_distance + 0.001f; d += step) { rings.push_back(d); }
        if (rings.back() < max_distance - 0.001f) { rings.push_back(max_distance); }
        for (auto d : rings)
        {
            auto count = d <= 0.0f ? 1 : std::max(1, static_cast<int>(std::ceil(2.0f * pi * d / step)));
            for (int i = 0; i < count; ++i)
            {
                auto angle = 2.0f * pi * static_cast<float>(i) / static_cast<float>(count);
                auto x = center->x + d * std::sin(angle);
                auto y = center->y + d * std::cos(angle);
                if (!inside_world({ x, y, 0.0f }) || !is_empty(x, y)) { continue; }
                return to_value(vec3{ clean(x), clean(y), 0.0f });
            }
        }
        return empty();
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
    value name_location(runtime& runtime, value::cref right)
    {
        auto loc = location_of(runtime, right, false);
        return loc ? std::string(loc->name()) : std::string("");
    }
    value setname_location_string(runtime& runtime, value::cref left, value::cref right)
    {
        auto loc = location_of(runtime, left);
        if (loc) { loc->name(right.data<d_string, std::string>()); }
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

    // = = = = = = = = = = = = = = = = Dates = = = = = = = = = = = = = = = =
    //
    // Arma maps a date onto the year as (day of year + time of day) / 365:
    // dateToNumber [2035,7,6,12,0] is 0.510959 and, as leap years have 366
    // days, 23:59 on December 31st of a leap year is 1.00274. numberToDate
    // inverts that (numberToDate [2008, 0.5324] is [2008,7,13,7,49]).

    bool is_leap_year(int64_t year)
    {
        return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    }
    int64_t days_in_year(int64_t year)
    {
        return is_leap_year(year) ? 366 : 365;
    }
    int64_t days_in_month(int64_t year, int64_t month)
    {
        static const int64_t days[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        if (month == 2 && is_leap_year(year)) { return 29; }
        return days[std::clamp<int64_t>(month, 1, 12) - 1];
    }
    // Reads [year, month, day, hour, minute]; hour and minute are optional.
    std::optional<std::array<double, 5>> date_of(runtime& runtime, value::cref val)
    {
        auto arr = val.data<d_array>();
        if (!arr->check_type(runtime, t_scalar(), 3, 5))
        {
            return {};
        }
        std::array<double, 5> date{ 0, 1, 1, 0, 0 };
        for (size_t i = 0; i < arr->size(); i++)
        {
            date[i] = arr->at(i).data<d_scalar, float>();
        }
        return date;
    }
    // floor(v) as an integer, kept within +-limit (and 0 for NaN) so
    // absurd script values cannot overflow the conversion.
    int64_t whole_of(double v, double limit)
    {
        if (std::isnan(v)) { return 0; }
        return static_cast<int64_t>(std::floor(std::clamp(v, -limit, limit)));
    }
    int64_t floor_div(int64_t a, int64_t b)
    {
        auto q = a / b;
        return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q;
    }
    // Days from January 1st of year 0 to January 1st of the given year
    // (negative before year 0), with the leap year rule of is_leap_year.
    int64_t days_before_year(int64_t year)
    {
        auto ceil_div = [](int64_t a, int64_t b) { return -floor_div(-a, b); };
        return 365 * year + ceil_div(year, 4) - ceil_div(year, 100) + ceil_div(year, 400);
    }
    double date_to_number(const std::array<double, 5>& date)
    {
        // Out of range months and days carry over like hours and minutes
        // do: month 13 is January of the next year, January 32nd is
        // February 1st, day 0 is the last day of the previous month.
        constexpr double limit = 1e7;
        auto year = whole_of(date[0], limit);
        auto month = whole_of(date[1], limit) - 1;
        auto month_year = year + floor_div(month, 12);
        month -= floor_div(month, 12) * 12;
        auto day_of_year = days_before_year(month_year) - days_before_year(year);
        for (int64_t m = 1; m <= month; m++) { day_of_year += days_in_month(month_year, m); }
        day_of_year += whole_of(date[2], limit) - 1;
        return (day_of_year + date[3] / 24.0 + date[4] / 1440.0) / 365.0;
    }
    std::array<float, 5> number_to_date(double year_in, double number)
    {
        auto year = static_cast<int64_t>(std::floor(year_in));
        if (!std::isfinite(number) || std::abs(number) > 1e9)
        {
            return { static_cast<float>(year), 1, 1, 0, 0 };
        }
        constexpr int64_t minutes_per_day = 1440;
        // The leap year pattern repeats every 400 years (146097 days).
        constexpr int64_t minutes_per_cycle = 146097 * minutes_per_day;
        auto minutes = static_cast<int64_t>(std::llround(number * 365.0 * minutes_per_day));
        auto cycles = minutes / minutes_per_cycle;
        if (minutes < 0 && minutes % minutes_per_cycle != 0) { cycles--; }
        minutes -= cycles * minutes_per_cycle;
        year += cycles * 400;
        while (minutes >= days_in_year(year) * minutes_per_day)
        {
            minutes -= days_in_year(year) * minutes_per_day;
            year++;
        }
        auto day_of_year = minutes / minutes_per_day;
        auto minute_of_day = minutes % minutes_per_day;
        int64_t month = 1;
        while (month < 12 && day_of_year >= days_in_month(year, month))
        {
            day_of_year -= days_in_month(year, month);
            month++;
        }
        return {
            static_cast<float>(year),
            static_cast<float>(month),
            static_cast<float>(day_of_year + 1),
            static_cast<float>(minute_of_day / 60),
            static_cast<float>(minute_of_day % 60)
        };
    }
    value date_to_value(const std::array<float, 5>& date)
    {
        return std::make_shared<d_array>(std::vector<value>{ date[0], date[1], date[2], date[3], date[4] });
    }

    value datetonumber_array(runtime& runtime, value::cref right)
    {
        auto date = date_of(runtime, right);
        if (!date) { return 0.0f; }
        return static_cast<float>(date_to_number(*date));
    }
    value numbertodate_array(runtime& runtime, value::cref right)
    {
        auto arr = right.data<d_array>();
        if (!arr->check_type(runtime, t_scalar(), 2))
        {
            return std::make_shared<d_array>();
        }
        return date_to_value(number_to_date(arr->at(0).data<d_scalar, float>(), arr->at(1).data<d_scalar, float>()));
    }
    value date_(runtime& runtime)
    {
        return date_to_value(runtime.storage<world_storage>().date);
    }
    value daytime_(runtime& runtime)
    {
        auto& date = runtime.storage<world_storage>().date;
        return date[3] + date[4] / 60.0f;
    }
    value setdate_array(runtime& runtime, value::cref right)
    {
        // No mission calendar advances the date here, so it only changes
        // through setDate. Out of range months/days/hours/minutes carry
        // over (e.g. 25:00 is 01:00 on the next day).
        auto date = date_of(runtime, right);
        if (!date) { return {}; }
        auto result = number_to_date((*date)[0], date_to_number(*date));
        // Arma's calendar has February 29th in a leap year but no December
        // 31st: setDate [1980,12,31,12,0] gives [1981,1,1,12,0].
        if (is_leap_year(static_cast<int64_t>(result[0])) && result[1] == 12 && result[2] == 31)
        {
            result = { result[0] + 1, 1, 1, result[3], result[4] };
        }
        runtime.storage<world_storage>().date = result;
        return {};
    }

    // = = = = = = = = = = = = = = = = Language = = = = = = = = = = = = = = = =

    // parseSimpleArray: numbers, strings in double or single quotes (quotes
    // escaped by doubling them), booleans, nested arrays and the nil
    // keywords nil/null/<null>/any. Keywords are case-insensitive and
    // whitespace is allowed anywhere between tokens.
    class simple_array_parser
    {
        std::string_view m_text;
        size_t m_pos = 0;
        static constexpr size_t max_depth = 512;

        void skip_whitespace()
        {
            while (m_pos < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_pos]))) { m_pos++; }
        }
        bool parse_string(value& out)
        {
            char quote = m_text[m_pos++];
            std::string result;
            while (m_pos < m_text.size())
            {
                char c = m_text[m_pos++];
                if (c == quote)
                {
                    if (m_pos < m_text.size() && m_text[m_pos] == quote)
                    {
                        result.push_back(quote);
                        m_pos++;
                        continue;
                    }
                    out = result;
                    return true;
                }
                result.push_back(c);
            }
            return false;
        }
        bool parse_number(value& out)
        {
            size_t start = m_pos;
            while (m_pos < m_text.size())
            {
                char c = m_text[m_pos];
                if (std::isdigit(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '+' || c == 'e' || c == 'E') { m_pos++; }
                else { break; }
            }
            std::string token(m_text.substr(start, m_pos - start));
            char* end = nullptr;
            double number = std::strtod(token.c_str(), &end);
            if (token.empty() || end != token.c_str() + token.size()) { return false; }
            out = static_cast<float>(number);
            return true;
        }
        bool parse_keyword(value& out)
        {
            size_t start = m_pos;
            while (m_pos < m_text.size() && (std::isalpha(static_cast<unsigned char>(m_text[m_pos])) || m_text[m_pos] == '<' || m_text[m_pos] == '>')) { m_pos++; }
            std::string token(m_text.substr(start, m_pos - start));
            std::transform(token.begin(), token.end(), token.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
            if (token == "true") { out = true; return true; }
            if (token == "false") { out = false; return true; }
            if (token == "nil" || token == "null" || token == "<null>" || token == "any") { out = value{}; return true; }
            return false;
        }
        bool parse_value(value& out, size_t depth)
        {
            skip_whitespace();
            if (m_pos >= m_text.size()) { return false; }
            char c = m_text[m_pos];
            if (c == '[') { return parse_array(out, depth + 1); }
            if (c == '"' || c == '\'') { return parse_string(out); }
            if (std::isdigit(static_cast<unsigned char>(c)) || c == '-' || c == '+' || c == '.') { return parse_number(out); }
            return parse_keyword(out);
        }
        bool parse_array(value& out, size_t depth)
        {
            if (depth > max_depth || m_pos >= m_text.size() || m_text[m_pos] != '[') { return false; }
            m_pos++;
            auto arr = std::make_shared<d_array>();
            skip_whitespace();
            if (m_pos < m_text.size() && m_text[m_pos] == ']')
            {
                m_pos++;
                out = value(arr);
                return true;
            }
            while (true)
            {
                value element;
                if (!parse_value(element, depth)) { return false; }
                arr->push_back(element);
                skip_whitespace();
                if (m_pos >= m_text.size()) { return false; }
                char c = m_text[m_pos++];
                if (c == ']') { break; }
                if (c != ',') { return false; }
            }
            out = value(arr);
            return true;
        }
    public:
        explicit simple_array_parser(std::string_view text) : m_text(text) {}
        std::optional<value> parse()
        {
            value result;
            skip_whitespace();
            if (!parse_array(result, 0)) { return {}; }
            skip_whitespace();
            if (m_pos != m_text.size()) { return {}; }
            return result;
        }
    };
    value parsesimplearray_string(runtime& runtime, value::cref right)
    {
        auto text = right.data<d_string, std::string>();
        auto result = simple_array_parser(text).parse();
        if (!result)
        {
            runtime.__logmsg(err::WarningMessage(diag(runtime), "parseSimpleArray", "Input is not a simple array, returning []."));
            return std::make_shared<d_array>();
        }
        return *result;
    }

    // Picks one of `count` values by weight with the VM's random generator
    // (std::rand, as random/selectRandom). Weights <= 0 are never picked.
    value select_weighted(runtime& runtime, size_t count, const std::function<value(size_t)>& value_at, const std::function<value(size_t)>& weight_at)
    {
        std::vector<double> weights;
        double total = 0;
        for (size_t i = 0; i < count; i++)
        {
            auto weight = weight_at(i);
            if (!weight.is<t_scalar>())
            {
                runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_scalar(), weight.type()));
                return {};
            }
            double w = std::max(0.0f, weight.data<d_scalar, float>());
            weights.push_back(w);
            total += w;
        }
        if (total <= 0) { return {}; }
        double pick = (static_cast<double>(std::rand()) / (static_cast<double>(RAND_MAX) + 1.0)) * total;
        size_t last = 0;
        for (size_t i = 0; i < count; i++)
        {
            if (weights[i] <= 0) { continue; }
            last = i;
            if (pick < weights[i]) { return value_at(i); }
            pick -= weights[i];
        }
        return value_at(last);
    }
    value selectrandomweighted_array(runtime& runtime, value::cref right)
    {
        // [value1, weight1, value2, weight2, ...]
        auto arr = right.data<d_array>();
        return select_weighted(runtime, arr->size() / 2,
            [&arr](size_t i) { return arr->at(i * 2); },
            [&arr](size_t i) { return arr->at(i * 2 + 1); });
    }
    value selectrandomweighted_array_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto values = left.data<d_array>();
        auto weights = right.data<d_array>();
        return select_weighted(runtime, std::min(values->size(), weights->size()),
            [&values](size_t i) { return values->at(i); },
            [&weights](size_t i) { return weights->at(i); });
    }

    // Seeded random numbers. Arma's generator is not documented, so these
    // use a fixed hash (splitmix64): same input, same output, every run.
    uint64_t mix(uint64_t x)
    {
        x += 0x9E3779B97F4A7C15ull;
        x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
        x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
        return x ^ (x >> 31);
    }
    // Uniform in [0, 1).
    double unit_of(uint64_t hash)
    {
        return static_cast<double>(hash >> 11) / 9007199254740992.0;
    }
    value random_scalar_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        // seed random x: [0, x], the seed truncated to an integer.
        auto seed = static_cast<int64_t>(std::trunc(left.data<d_scalar, float>()));
        double u = static_cast<double>(mix(static_cast<uint64_t>(seed)) >> 11) / 9007199254740991.0;
        return static_cast<float>(u * right.data<d_scalar, float>());
    }
    value random_scalar_array(runtime& runtime, value::cref left, value::cref right)
    {
        // seed random [x, y]: value noise in [0, 1) - random values on the
        // integer grid, smoothly interpolated in between.
        auto arr = right.data<d_array>();
        if (!arr->check_type(runtime, t_scalar(), 2, 3)) { return {}; }
        auto seed = static_cast<uint64_t>(static_cast<int64_t>(std::trunc(left.data<d_scalar, float>())));
        double x = arr->at(0).data<d_scalar, float>();
        double y = arr->at(1).data<d_scalar, float>();
        double fx = std::floor(x);
        double fy = std::floor(y);
        auto lattice = [seed](double gx, double gy) {
            auto ix = static_cast<uint64_t>(static_cast<int64_t>(gx));
            auto iy = static_cast<uint64_t>(static_cast<int64_t>(gy));
            return unit_of(mix(mix(mix(seed) ^ ix) ^ iy));
        };
        auto smooth = [](double t) { return t * t * (3.0 - 2.0 * t); };
        double tx = smooth(x - fx);
        double ty = smooth(y - fy);
        double top = lattice(fx, fy) + (lattice(fx + 1, fy) - lattice(fx, fy)) * tx;
        double bottom = lattice(fx, fy + 1) + (lattice(fx + 1, fy + 1) - lattice(fx, fy + 1)) * tx;
        double result = top + (bottom - top) * ty;
        return static_cast<float>(std::clamp(result, 0.0, std::nextafter(1.0, 0.0)));
    }

    value compilefinal_string(runtime& runtime, value::cref right)
    {
        // Same as compile. Final (read-only) variables are not modeled in
        // this VM, so later assignments are not prevented.
        auto code = right.data<d_string, std::string>();
        auto res = runtime.parser_sqf().parse(runtime, code, runtime.context_active().current_frame().diag_info_from_position().path);
        if (!res.has_value())
        {
            runtime.__runtime_error() = true;
            return {};
        }
        return *res;
    }
    value compilefinal_any(runtime& runtime, value::cref right)
    {
        // compileFinal code / hashMap: the value itself (no read-only mode).
        return right;
    }

    // = = = = = = = = = = = = = = = = Weather = = = = = = = = = = = = = = = =
    //
    // No weather is simulated in this headless engine. Overcast, rain, fog
    // (with its decay and base altitude) and the rainbow are plain values
    // that the set commands move linearly from where they are to the target
    // over the transition time, measured on the clock time reads (seconds
    // since the VM started). A transition time of 0 applies the change at
    // once, forceWeatherChange completes every pending change, and a new
    // change of a value starts from wherever the previous one has got to.
    // The getters read the interpolated value, the forecast getters the
    // target. The engine never picks random forecasts of its own, so
    // nothing changes unless a script asks for it. The start values are
    // those of a new Eden mission: overcast 0.3, no rain, no fog, no rainbow.

    double weather_clock(runtime& runtime)
    {
        auto elapsed = std::chrono::system_clock::now() - runtime.runtime_timestamp();
        return std::chrono::duration<double>(elapsed).count();
    }
    struct weather_value
    {
        float from;
        float to;
        double start = 0;
        double duration = 0;
        explicit weather_value(float initial = 0) : from(initial), to(initial) {}

        float at(double now) const
        {
            if (duration <= 0 || now >= start + duration) { return to; }
            auto progress = std::max(0.0, (now - start) / duration);
            return static_cast<float>(from + (to - from) * progress);
        }
        void change(double now, float target, double time)
        {
            from = at(now);
            to = target;
            start = now;
            duration = std::isfinite(time) ? std::max(0.0, time) : 0.0;
        }
        void finish()
        {
            from = to;
            duration = 0;
        }
    };
    class weather_storage : public sqf::runtime::runtime::datastorage
    {
    public:
        weather_value overcast{ 0.3f };
        weather_value rain;
        weather_value fog;
        weather_value fog_decay;
        weather_value fog_base;
        weather_value rainbow;
        // When the weather change setFog started ends (nextWeatherChange).
        double next_change = 0;
        std::array<weather_value*, 6> all() { return { &overcast, &rain, &fog, &fog_decay, &fog_base, &rainbow }; }
        virtual ~weather_storage() override {}
    };
    weather_storage& weather(runtime& runtime) { return runtime.storage<weather_storage>(); }
    float clamp_to(float value, float min, float max)
    {
        if (!std::isfinite(value)) { return min; }
        return std::clamp(value, min, max);
    }

    value overcast_(runtime& runtime) { return weather(runtime).overcast.at(weather_clock(runtime)); }
    value overcastforecast_(runtime& runtime) { return weather(runtime).overcast.to; }
    value rain_(runtime& runtime) { return weather(runtime).rain.at(weather_clock(runtime)); }
    value fog_(runtime& runtime) { return weather(runtime).fog.at(weather_clock(runtime)); }
    value fogforecast_(runtime& runtime) { return weather(runtime).fog.to; }
    value fogparams_(runtime& runtime)
    {
        auto& w = weather(runtime);
        auto now = weather_clock(runtime);
        return std::vector<value>{ w.fog.at(now), w.fog_decay.at(now), w.fog_base.at(now) };
    }
    value rainbow_(runtime& runtime) { return weather(runtime).rainbow.at(weather_clock(runtime)); }
    value nextweatherchange_(runtime& runtime)
    {
        return static_cast<float>(std::max(0.0, weather(runtime).next_change - weather_clock(runtime)));
    }
    value forceweatherchange_(runtime& runtime)
    {
        auto& w = weather(runtime);
        for (auto* v : w.all()) { v->finish(); }
        w.next_change = 0;
        return {};
    }
    value setovercast_scalar_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        weather(runtime).overcast.change(weather_clock(runtime), clamp_to(right.data<d_scalar, float>(), 0, 1), left.data<d_scalar, float>());
        return {};
    }
    value setrain_scalar_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        weather(runtime).rain.change(weather_clock(runtime), clamp_to(right.data<d_scalar, float>(), 0, 1), left.data<d_scalar, float>());
        return {};
    }
    value setrainbow_scalar_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        weather(runtime).rainbow.change(weather_clock(runtime), clamp_to(right.data<d_scalar, float>(), 0, 1), left.data<d_scalar, float>());
        return {};
    }
    void set_fog(runtime& runtime, float time, float fog, std::optional<float> decay, std::optional<float> base)
    {
        auto& w = weather(runtime);
        auto now = weather_clock(runtime);
        w.fog.change(now, clamp_to(fog, 0, 1), time);
        if (decay) { w.fog_decay.change(now, clamp_to(*decay, -1, 1), time); }
        if (base) { w.fog_base.change(now, clamp_to(*base, -5000, 5000), time); }
        w.next_change = now + w.fog.duration;
    }
    value setfog_scalar_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        set_fog(runtime, left.data<d_scalar, float>(), right.data<d_scalar, float>(), {}, {});
        return {};
    }
    value setfog_scalar_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto arr = right.data<d_array>();
        if (!arr->check_type(runtime, t_scalar(), 3)) { return {}; }
        set_fog(runtime, left.data<d_scalar, float>(), arr->at(0).data<d_scalar, float>(), arr->at(1).data<d_scalar, float>(), arr->at(2).data<d_scalar, float>());
        return {};
    }

    // = = = = = = = = = = = = = = = = World / config = = = = = = = = = = = = = = = =

    value worldname_(runtime& runtime)
    {
        // The headless world stands in for Altis (worldSize is 15360).
        return std::string("Altis");
    }
    value missionconfigfile_(runtime& runtime)
    {
        // There is one config tree: description.ext is loaded into it along
        // with the game config, so this is the same root as configFile.
        return runtime.confighost().root();
    }
    value configsourcemod_config(runtime& runtime, value::cref right)
    {
        // No mods are loaded in this headless engine: "" (vanilla).
        return std::string("");
    }
}

void sqf::operators::ops_world(::sqf::runtime::runtime& runtime)
{
    using namespace sqf::runtime::sqfop;

    // Netids are never reused: a deleted object's entries could never be
    // read again.
    runtime.storage<object::object_storage>().on_destroy([](::sqf::runtime::runtime& runtime, object& obj) {
        auto& storage = runtime.storage<world_storage>();
        storage.orientations.erase(obj.netid());
        storage.fly_in_heights.erase(obj.netid());
    });

    // Control flow
    runtime.register_sqfop(nular("break", "Leaves the innermost loop (for, forEach, while, count, select, findIf, apply, ...) at once; execution continues after the loop statement. count/select/apply then return what they collected so far, findIf -1, other loops nil. Outside of a loop it is ignored with a warning.", break_));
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
    runtime.register_sqfop(unary("selectionNames", t_object(), "Returns the named selections of the object's model. No models are loaded in this headless engine, so this is always [].", selectionnames_object));
    runtime.register_sqfop(binary(4, "selectionNames", t_object(), t_string(), "Returns the named selections of the given LOD (by name) of the object's model. No models are loaded, so this is always [].", selectionnames_object_any));
    runtime.register_sqfop(binary(4, "selectionNames", t_object(), t_scalar(), "Returns the named selections of the given LOD (by resolution) of the object's model. No models are loaded, so this is always [].", selectionnames_object_any));
    runtime.register_sqfop(binary(4, "flyInHeight", t_object(), t_scalar(), "Sets the altitude in meters an aircraft's AI flies at. No AI flies here: the value is stored and setVehiclePosition \"FLY\" lifts the aircraft to it.", flyinheight_object_scalar));
    runtime.register_sqfop(binary(4, "flyInHeight", t_object(), t_array(), "[altitude, forced]: as the number form. No AI flies here, so forced changes nothing.", flyinheight_object_array));
    runtime.register_sqfop(binary(4, "setVehiclePosition", t_object(), t_array(), "[position, markers, placement, special]: moves the object to the position (an array or object) or one of the listed markers, picked at random, within the placement radius, upright with its heading kept. The world is flat and empty: the object lands on the ground (z = 0), except that \"FLY\" lifts crewed air vehicles (config kind Air; without config, objects given a flyInHeight) to their flyInHeight (the one the flyInHeight command set, else the config's, 50 m without one). Returns true on success.", setvehicleposition_object_array));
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
    runtime.register_sqfop(binary(4, "findEmptyPosition", t_array(), t_array(), "center findEmptyPosition [areaRadius, maxDistance, vehicleType]: the nearest position within maxDistance of the center whose circle of areaRadius (or the vehicleType's footprint, if bigger) overlaps no object, as Position3D, or [] if there is none. No models are loaded: every object takes the footprint of its boundingBox approximation, a class missing from the config is vehicle-sized, and moving objects, crew and logics are ignored. Candidates lie on rings 1 m apart (coarser past 50 m), clockwise from north. Outside the world it returns the center.", findemptyposition_array_array));
    runtime.register_sqfop(unary("entities", t_string(), "Returns all entities of the type (isKindOf, \"\" for all), dead ones included, crew excluded.", entities_string));
    runtime.register_sqfop(unary("entities", t_array(), "Returns all entities matching [includeTypes, excludeTypes, includeCrew, excludeDead].", entities_array));
    runtime.register_sqfop(nular("vehicles", "Returns all vehicles (every object that is not a man).", vehicles_));
    runtime.register_sqfop(unary("attachedObjects", t_object(), "Returns the objects attached to the object via attachTo.", attachedobjects_object));
    runtime.register_sqfop(unary("detach", t_object(), "Detaches an object attached via attachTo.", detach_object));
    runtime.register_sqfop(unary("calculatePath", t_array(), "[type, behaviour, from, to]: returns the agent that calculates the path. There is no path network in this headless engine, so the agent is created at `from` and its PathCalculated event never fires.", calculatepath_array));

    // Map grid and polygons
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
    runtime.register_sqfop(unary("name", t_location(), "Returns the location's name, as setName set it (\"\" until then). Its displayed text is text.", name_location));
    runtime.register_sqfop(binary(4, "setName", t_location(), t_string(), "Sets the location's name, read back by name.", setname_location_string));
    runtime.register_sqfop(binary(4, "setType", t_location(), t_string(), "Sets the location's type.", settype_location_string));
    runtime.register_sqfop(unary("className", t_location(), "Returns the location's CfgWorlds class name. Only scripted locations exist in this headless engine and they have none, so this is \"\".", classname_location));
    runtime.register_sqfop(unary("nearestLocations", t_array(), "[position, [types], radius, sortPosition]: the locations of the types (all for []) within the radius (2D), nearest to sortPosition (default: position) first. Only scripted locations (createLocation) exist in this headless engine.", nearestlocations_array));
    runtime.register_sqfop(unary("nearestLocation", t_array(), "[position, type]: the nearest location of the type (any for \"\"), or locationNull. Only scripted locations (createLocation) exist in this headless engine.", nearestlocation_array));

    // Dates
    runtime.register_sqfop(nular("date", "Returns the mission date [year, month, day, hour, minute]. No mission calendar advances it in this headless engine: it starts at [2024, 1, 1, 12, 0] and only changes through setDate.", date_));
    runtime.register_sqfop(nular("dayTime", "Returns the time of day of the mission date in hours (hour + minute / 60).", daytime_));
    runtime.register_sqfop(unary("setDate", t_array(), "Sets the mission date [year, month, day, hour, minute]. Out of range values carry over (e.g. hour 25 is 01:00 the next day, month 13 is January of the next year). As in Arma, a leap year has no December 31st: it becomes January 1st of the next year.", setdate_array));
    runtime.register_sqfop(unary("dateToNumber", t_array(), "Converts a date [year, month, day, hour, minute] to (day of year + time of day) / 365: 0 at January 1st 00:00, 1 at the end of a normal year, 1.00274 at the end of a leap year.", datetonumber_array));
    runtime.register_sqfop(unary("numberToDate", t_array(), "Converts [year, number] back to a date [year, month, day, hour, minute] (rounded to the minute), the inverse of dateToNumber. Numbers outside the year carry over into the next/previous years.", numbertodate_array));

    // Language
    runtime.register_sqfop(unary("parseSimpleArray", t_string(), "Parses a string holding a simple array (numbers, strings in double or single quotes, true/false, nil/null/<null>/any and nested arrays) into an array. Invalid input gives [].", parsesimplearray_string));
    runtime.register_sqfop(unary("selectRandomWeighted", t_array(), "[value1, weight1, value2, weight2, ...]: a random value picked by weight. Weights <= 0 are never picked; nil when no weight is positive.", selectrandomweighted_array));
    runtime.register_sqfop(binary(4, "selectRandomWeighted", t_array(), t_array(), "values selectRandomWeighted weights: a random value picked by weight (the shorter array decides the count). Weights <= 0 are never picked; nil when no weight is positive.", selectrandomweighted_array_array));
    runtime.register_sqfop(binary(4, "random", t_scalar(), t_scalar(), "seed random x: a number from 0 to x (both included) that only depends on the seed (truncated to an integer).", random_scalar_scalar));
    runtime.register_sqfop(binary(4, "random", t_scalar(), t_array(), "seed random [x, y]: seeded value noise in [0, 1) at the given texture coordinates - the same seed and coordinates always give the same value.", random_scalar_array));
    runtime.register_sqfop(unary("compileFinal", t_string(), "Compiles the expression like compile. Final (read-only) variables are not modeled in this VM, so the result can still be overwritten.", compilefinal_string));
    runtime.register_sqfop(unary("compileFinal", t_code(), "Returns the code. Final (read-only) variables are not modeled in this VM.", compilefinal_any));
    runtime.register_sqfop(unary("compileFinal", t_hashmap(), "Returns the hashmap. Read-only hashmaps are not modeled in this VM.", compilefinal_any));

    // Weather
    runtime.register_sqfop(nular("overcast", "Returns the current overcast (0..1). No weather is simulated: it starts at 0.3 (a new Eden mission) and only changes through setOvercast, moving linearly to the target over the transition time on the clock time reads.", overcast_));
    runtime.register_sqfop(nular("overcastForecast", "Returns the overcast that setOvercast is moving to (the current overcast once no change is pending). The engine never picks random forecasts here.", overcastforecast_));
    runtime.register_sqfop(nular("rain", "Returns the current rain density (0..1). It starts at 0 and only changes through setRain, moving linearly to the target over the transition time. Rain is not tied to overcast here.", rain_));
    runtime.register_sqfop(nular("fog", "Returns the current fog density (0..1). It starts at 0 and only changes through setFog, moving linearly to the target over the transition time.", fog_));
    runtime.register_sqfop(nular("fogForecast", "Returns the fog density that setFog is moving to (the current fog once no change is pending). The engine never picks random forecasts here.", fogforecast_));
    runtime.register_sqfop(nular("fogParams", "Returns the current fog as [fogValue, fogDecay, fogBase], as set by setFog (all 0 at the start).", fogparams_));
    runtime.register_sqfop(nular("rainbow", "Returns the current rainbow intensity (0..1). It starts at 0 and only changes through setRainbow.", rainbow_));
    runtime.register_sqfop(nular("nextWeatherChange", "Returns the seconds left until the weather change setFog started is done (setOvercast does not set it, as in Arma), 0 when none is pending. The engine never schedules random weather changes here.", nextweatherchange_));
    runtime.register_sqfop(nular("forceWeatherChange", "Completes every pending overcast, rain, fog and rainbow change at once.", forceweatherchange_));
    runtime.register_sqfop(binary(4, "setOvercast", t_scalar(), t_scalar(), "time setOvercast overcast: moves the overcast (clamped to 0..1) linearly to the value over the given seconds on the clock time reads; 0 changes it at once. A new change starts from the current value.", setovercast_scalar_scalar));
    runtime.register_sqfop(binary(4, "setRain", t_scalar(), t_scalar(), "time setRain rain: moves the rain density (clamped to 0..1) linearly to the value over the given seconds on the clock time reads; 0 changes it at once. Rain is not tied to overcast here.", setrain_scalar_scalar));
    runtime.register_sqfop(binary(4, "setFog", t_scalar(), t_scalar(), "time setFog fog: moves the fog density (clamped to 0..1) linearly to the value over the given seconds on the clock time reads; 0 changes it at once. Sets nextWeatherChange to the transition time.", setfog_scalar_scalar));
    runtime.register_sqfop(binary(4, "setFog", t_scalar(), t_array(), "time setFog [fogValue, fogDecay, fogBase]: like the number form, also moving the decay (-1..1) and the base altitude (-5000..5000 m), read back by fogParams.", setfog_scalar_array));
    runtime.register_sqfop(binary(4, "setRainbow", t_scalar(), t_scalar(), "time setRainbow rainbow: moves the rainbow intensity (clamped to 0..1) linearly to the value over the given seconds; 0 changes it at once.", setrainbow_scalar_scalar));

    // World and config
    runtime.register_sqfop(nular("worldName", "Returns the name of the world. The flat headless world stands in for Altis (see worldSize).", worldname_));
    runtime.register_sqfop(nular("missionConfigFile", "Returns the root of the mission config (description.ext). There is a single config tree here, so this is the same root as configFile.", missionconfigfile_));
    runtime.register_sqfop(unary("configSourceMod", t_config(), "Returns the mod directory the config class was loaded from. No mods are loaded in this headless engine, so this is \"\" (vanilla).", configsourcemod_config));
}

bool sqf::operators::world::is_kind_of(::sqf::runtime::runtime& runtime, const ::sqf::types::object& obj, std::string_view type)
{
    return object_kind_of(runtime, obj, type);
}

bool sqf::operators::world::is_crew(const ::sqf::types::object& obj)
{
    return ::is_crew(obj);
}

void sqf::operators::world::reset_orientation(::sqf::runtime::runtime& runtime, const ::sqf::types::object& obj)
{
    runtime.storage<world_storage>().orientations.erase(obj.netid());
}
