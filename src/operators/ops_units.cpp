#include "ops_units.h"
#include "../runtime/value.h"
#include "../runtime/logging.h"
#include "../runtime/runtime.h"
#include "../runtime/sqfop.h"
#include "../runtime/d_string.h"
#include "../runtime/d_scalar.h"
#include "../runtime/d_boolean.h"
#include "../runtime/d_array.h"
#include "../runtime/d_code.h"
#include "../runtime/vec.h"

#include "object.h"
#include "group.h"
#include "d_object.h"
#include "d_group.h"
#include "d_side.h"
#include "d_config.h"
#include "d_text.h"
#include "ops_world.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace err = logmessage::runtime;
using namespace sqf::runtime;
using namespace sqf::types;
using namespace std::string_literals;

// = = = = = = = = = = = = = = = = = = = = = = = = = = = = = = = = = = = = = =
// Units, groups, AI orders, vehicles/crew, waypoints, triggers, simulation and
// visibility state, mission/session queries.
//
// This headless engine has no AI, no physics, no renderer, no terrain and no
// network. Everything here therefore models what a script can observe: state
// a script sets is stored and read back (setX -> X), returns have the shape and
// defaults Arma gives them, and orders that would only steer the AI are
// accepted and recorded but have no further effect. Per-object and per-group
// state lives in units_storage below, keyed by netid (netids are never reused),
// so the shared object/group classes only gained small accessors (object::
// set_crew/parent_object setter, group_storage iteration) and destroy
// listeners, through which a deleted object's or group's state is erased.
// = = = = = = = = = = = = = = = = = = = = = = = = = = = = = = = = = = = = = =

namespace
{
    // ----------------------------------------------------------------- state

    struct knowledge_entry
    {
        std::weak_ptr<object> target;
        float knows_about = 0;
        float last_seen = 0;
    };

    struct seat
    {
        std::string role;               // "driver", "gunner", "commander", "turret" or "cargo" (fullCrew spelling)
        int cargo_index = -1;           // cargo seats only
        std::vector<float> turret;      // turret seats only (gunner/commander included)
        bool person_turret = false;     // FFV seat
        bool create_ai = false;         // createVehicleCrew fills it
        bool locked = false;
        std::weak_ptr<object> unit;
    };

    struct hitpoint
    {
        std::string name;
        std::string selection;
        float damage = 0;
    };

    struct trigger_data
    {
        bool is_trigger = false;
        std::string type = "NONE";
        float a = 0, b = 0, angle = 0, c = -1;
        bool rectangle = false;
        std::string activation_by = "NONE";
        std::string activation_type = "PRESENT";
        bool repeating = false;
        std::string condition = "this";
        std::string on_activation;
        std::string on_deactivation;
        float interval = 0.5f;
        std::string text;
        std::array<float, 3> timeout = { 0, 0, 0 };
        bool timeout_interruptible = false;
        std::optional<d_side::side> side;
    };

    struct object_state
    {
        // identity
        std::optional<std::string> name;
        std::string rank = "PRIVATE";
        bool agent = false;
        bool simple_object = false;
        std::optional<float> owner;
        std::string speaker;
        std::optional<std::string> face;  // setFace; unset: default_face

        // AI
        float skill = 0.5f;
        std::vector<std::pair<std::string, float>> sub_skills;
        std::string behaviour;          // empty: follow group
        std::string combat_mode;        // only used while groupless
        std::string formation;          // only used while groupless
        std::string speed_mode;         // only used while groupless
        std::string unit_pos = "AUTO";
        float force_speed = -1;
        float limit_speed = -1;
        float fleeing = 0.5f;
        bool force_walk = false;
        bool stopped = false;
        bool unconscious = false;
        bool fatigue_enabled = true;
        float fatigue = 0;
        std::optional<float> captive_num;
        bool allow_get_in = true;
        std::vector<knowledge_entry> knowledge;
        float score = 0;
        float rating = 0;
        // setDestination, read back by expectedDestination
        bool has_destination = false;
        vec3 destination;
        std::string planning_mode = "DoNotPlan";
        bool force_replan = false;

        // setUserActionText window texts [background, foreground] per action id
        std::vector<std::pair<size_t, std::array<value, 2>>> action_window_texts;

        // animation
        std::string move;               // empty: default for the object kind
        std::string action;
        std::vector<std::pair<std::string, float>> animation_phases;

        // vehicle
        bool layout_initialized = false;
        std::vector<seat> seats;
        float fuel = 1;
        float fuel_cargo = 0;
        float ammo_cargo = 0;
        float repair_cargo = 0;
        bool engine_on = false;
        int lock = 1;
        bool autonomous = false;
        float convoy_separation = 0;
        float light_brightness = 0;
        std::optional<float> mass;

        // vehicle assignment of a unit
        std::weak_ptr<object> assigned_vehicle;
        std::string assigned_role;      // "driver", "gunner", "commander", "turret", "cargo"
        std::vector<float> assigned_turret;
        int assigned_cargo_index = -1;

        // damage model
        bool hitpoints_initialized = false;
        std::vector<hitpoint> hitpoints;

        // visibility / simulation
        bool hidden = false;
        bool simulation = true;
        bool dynamic_simulation = false;
        std::optional<bool> trigger_dynamic_simulation;
        bool weapon_disassembly = true;
        std::vector<std::string> textures;
        std::string flag_texture;       // setFlagTexture, read back by flagTexture

        // triggers
        trigger_data trigger;

        // curator modules
        std::vector<std::weak_ptr<object>> curator_editable;
    };

    struct waypoint
    {
        vec3 position;
        float placement_radius = 0;
        std::string name;
        std::string type = "MOVE";
        std::string speed = "UNCHANGED";
        std::string behaviour = "UNCHANGED";
        std::string combat_mode = "NO CHANGE";
        std::string formation = "NO CHANGE";
        std::string condition = "true";
        std::string on_activation;
        float completion_radius = 0;
        std::array<float, 3> timeout = { 0, 0, 0 };
        std::string description;
        std::string script;
        int house_position = -1;
        bool visible = true;
    };

    struct group_state
    {
        bool initialized = false;
        std::string behaviour = "AWARE";
        std::string combat_mode = "YELLOW";
        std::string formation = "WEDGE";
        std::string speed_mode = "NORMAL";
        float fleeing = 0.5f;
        float form_dir = 0;
        std::string gun_lights = "Auto";    // enableGunLights: "Auto", "ForceOn" or "ForceOff"
        bool lock_wp = false;
        bool delete_when_empty = false;
        bool dynamic_simulation = false;
        float owner = 2;
        std::vector<waypoint> waypoints;
        size_t current_waypoint = 0;
        std::vector<knowledge_entry> knowledge;
        std::vector<std::weak_ptr<object>> vehicles;
    };

    // setFriend/getFriend values [from][to]. The defaults are Arma's, as
    // listed on the BIKI's Side Relations page (a new mission, independent
    // friendly to west): 1 where the side is friendly, 0 where it is not.
    using friendship_table = std::array<std::array<float, d_side::__MAX_SIDE>, d_side::__MAX_SIDE>;
    friendship_table default_friendship()
    {
        using S = d_side::side;
        friendship_table t{};
        auto friends = [&t](S from, std::initializer_list<S> to) { for (auto s : to) { t[from][s] = 1; } };
        friends(S::East, { S::East, S::Civilian });
        friends(S::West, { S::West, S::Guerilla, S::Civilian });
        friends(S::Guerilla, { S::West, S::Guerilla, S::Civilian });
        friends(S::Civilian, { S::West, S::Guerilla, S::Civilian });
        friends(S::Logic, { S::East, S::West, S::Guerilla, S::Civilian });
        // Everybody is friendly to sideFriendly.
        for (auto& row : t) { row[S::Friendly] = 1; }
        return t;
    }

    struct session_state
    {
        float time_multiplier = 1;
        friendship_table friendship = default_friendship();
        bool dynamic_simulation_system = false;
        std::vector<std::pair<std::string, float>> dynamic_simulation_distances = {
            { "GROUP", 500 }, { "VEHICLE", 350 }, { "EMPTYVEHICLE", 250 }, { "PROP", 50 }
        };
        // setDynamicSimulationDistanceCoef multipliers. Arma only documents
        // "IsMoving" (default 2); other classes are stored too and default 1.
        std::vector<std::pair<std::string, float>> dynamic_simulation_coefs = { { "ISMOVING", 2 } };
        std::vector<std::weak_ptr<object>> remains_collector;
        size_t saves = 0;
    };

    class units_storage : public sqf::runtime::runtime::datastorage
    {
    public:
        std::unordered_map<size_t, object_state> objects;
        std::unordered_map<size_t, group_state> groups;
        session_state session;
        // netId: one counter for objects and groups, so no two of them ever
        // share an id; an id is handed out on the first netId call.
        struct net_entity
        {
            bool is_group;
            size_t netid;
        };
        std::unordered_map<size_t, size_t> object_net_ids;
        std::unordered_map<size_t, size_t> group_net_ids;
        std::unordered_map<size_t, net_entity> net_entities;
        size_t next_net_id = 1;
        virtual ~units_storage() override {}
    };

    units_storage& store(runtime& rt) { return rt.storage<units_storage>(); }
    object_state& state(runtime& rt, const object& obj) { return store(rt).objects[obj.netid()]; }
    group_state& state(runtime& rt, const group& grp)
    {
        auto& gs = store(rt).groups[grp.netid()];
        if (!gs.initialized)
        {
            // Every Arma group starts out with waypoint 0 at its initial
            // position; the first waypoint a script adds is index 1, which is
            // also what currentWaypoint points at.
            gs.initialized = true;
            waypoint wp0;
            auto leader = grp.leader();
            if (leader && !leader->is_null())
            {
                wp0.position = leader->value()->position();
            }
            gs.waypoints.push_back(wp0);
            gs.current_waypoint = 1;
        }
        return gs;
    }
    session_state& session(runtime& rt) { return store(rt).session; }

    // --------------------------------------------------------------- helpers

    sqf::runtime::diagnostics::diag_info diag(runtime& rt) { return rt.context_active().current_frame().diag_info_from_position(); }

    void warn(runtime& rt, const std::string& source, const std::string& message)
    {
        rt.__logmsg(err::WarningMessage(diag(rt), source, message));
    }
    void warn_null(runtime& rt)
    {
        rt.__logmsg(err::ExpectedNonNullValueWeak(diag(rt)));
    }

    std::string to_upper(std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(), [](char c) { return (char)std::toupper((unsigned char)c); });
        return s;
    }
    std::string to_lower(std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(), [](char c) { return (char)std::tolower((unsigned char)c); });
        return s;
    }
    bool iequals(const std::string& a, const std::string& b) { return to_upper(a) == to_upper(b); }

    float clamp01(float f) { return f < 0 ? 0 : f > 1 ? 1 : f; }

    float mission_time(runtime& rt)
    {
        // Same clock the time command reads.
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now() - rt.runtime_timestamp()).count();
        return (float)ms * 0.001f;
    }

    std::shared_ptr<object> obj_of(value::cref v)
    {
        auto d = v.data_try<d_object>();
        if (!d || d->is_null()) { return {}; }
        return d->value();
    }
    std::shared_ptr<group> grp_of(value::cref v)
    {
        auto d = v.data_try<d_group>();
        if (!d || d->is_null()) { return {}; }
        return d->value();
    }
    value obj_value(const std::shared_ptr<object>& o)
    {
        if (!o) { return value(std::make_shared<d_object>()); }
        return value(std::make_shared<d_object>(o));
    }
    value grp_value(const std::shared_ptr<group>& g)
    {
        if (!g) { return value(std::make_shared<d_group>()); }
        return value(std::make_shared<d_group>(g));
    }
    std::shared_ptr<group> group_of(const object& o)
    {
        auto g = o.group();
        if (!g || g->is_null()) { return {}; }
        return g->value();
    }
    std::shared_ptr<object> parent_of(const object& o)
    {
        auto p = o.parent_object();
        if (!p || p->is_null()) { return {}; }
        return p->value();
    }
    bool is_unit(const object& o) { return !o.is_vehicle(); }

    std::string str_of(value::cref v, std::string def = {})
    {
        auto s = v.data_try<d_string>();
        return s ? std::string(s->value()) : def;
    }
    float num_of(value::cref v, float def = 0)
    {
        return v.data_try<d_scalar, float>(def);
    }
    bool bool_of(value::cref v, bool def = false)
    {
        return v.data_try<d_boolean, bool>(def);
    }

    value vec3_value(const vec3& v) { return std::vector<value>{ v.x, v.y, v.z }; }
    value path_value(const std::vector<float>& path)
    {
        std::vector<value> out;
        for (auto f : path) { out.push_back(f); }
        return out;
    }
    std::optional<std::vector<float>> path_of(value::cref v)
    {
        auto arr = v.data_try<d_array>();
        if (!arr) { return std::nullopt; }
        std::vector<float> out;
        for (auto& it : *arr)
        {
            if (!it.is<t_scalar>()) { return std::nullopt; }
            out.push_back(it.data<d_scalar, float>());
        }
        return out;
    }

    /// <summary>
    /// Reads a position the way Arma accepts one for "center"/"target" arguments:
    /// [x, y] or [x, y, z], an object (its position) or a group (its leader's position).
    /// </summary>
    std::optional<vec3> position_of(runtime& rt, value::cref v)
    {
        if (auto arr = v.data_try<d_array>())
        {
            if (arr->size() < 2 || arr->size() > 3) { return std::nullopt; }
            for (auto& it : *arr) { if (!it.is<t_scalar>()) { return std::nullopt; } }
            return vec3(arr->at(0).data<d_scalar, float>(), arr->at(1).data<d_scalar, float>(), arr->size() > 2 ? arr->at(2).data<d_scalar, float>() : 0.0f);
        }
        if (auto o = obj_of(v)) { return o->position(); }
        if (auto g = grp_of(v))
        {
            auto leader = g->leader();
            if (leader && !leader->is_null()) { return leader->value()->position(); }
            if (!g->empty() && !(*g->begin())->is_null()) { return (*g->begin())->value()->position(); }
        }
        return std::nullopt;
    }

    /// <summary>
    /// Units named by an "Object or Array of Objects" (or Group) argument. Nulls are skipped.
    /// </summary>
    std::vector<std::shared_ptr<object>> objects_of(value::cref v)
    {
        std::vector<std::shared_ptr<object>> out;
        if (auto o = obj_of(v)) { out.push_back(o); }
        else if (auto g = grp_of(v))
        {
            for (auto& it : *g) { if (!it->is_null()) { out.push_back(it->value()); } }
        }
        else if (auto arr = v.data_try<d_array>())
        {
            for (auto& it : *arr) { if (auto o2 = obj_of(it)) { out.push_back(o2); } }
        }
        return out;
    }

    bool one_of(const std::string& s, std::initializer_list<const char*> list)
    {
        for (auto it : list) { if (s == it) { return true; } }
        return false;
    }

    /// <summary>
    /// Drops the entries of deleted objects from a list of weak references,
    /// so lists that only ever grow by script calls stay bounded.
    /// </summary>
    void prune_expired(std::vector<std::weak_ptr<object>>& list)
    {
        list.erase(std::remove_if(list.begin(), list.end(), [](const std::weak_ptr<object>& w) { return w.expired(); }), list.end());
    }

    // --------------------------------------------------------- group helpers

    /// <summary>
    /// Group leader: whoever setLeader/selectLeader chose while still a member,
    /// otherwise the first member. objNull for an empty group.
    /// </summary>
    std::shared_ptr<object> leader_of(const group& g)
    {
        auto l = g.leader();
        if (l && !l->is_null())
        {
            auto lo = l->value();
            for (auto& it : g) { if (!it->is_null() && it->value() == lo) { return lo; } }
        }
        for (auto& it : g) { if (!it->is_null()) { return it->value(); } }
        return {};
    }

    void leave_group(runtime& rt, const std::shared_ptr<object>& unit)
    {
        auto old = group_of(*unit);
        if (!old) { return; }
        old->erase(unit.get());
        auto l = old->leader();
        if (l && !l->is_null() && l->value() == unit)
        {
            auto next = leader_of(*old);
            old->leader(next ? std::make_shared<d_object>(next) : std::make_shared<d_object>());
        }
        unit->group(std::make_shared<d_group>());
        if (old->empty() && store(rt).groups.count(old->netid()) && state(rt, *old).delete_when_empty)
        {
            old->destroy(rt);
        }
    }

    std::shared_ptr<object> effective_commander(runtime& rt, const object& veh);
}

// ------------------------------------------------------- public hook API

void sqf::operators::units::join_group(sqf::runtime::runtime& rt, const std::shared_ptr<object>& unit, const std::shared_ptr<group>& grp)
{
    if (!unit) { return; }
    auto old = group_of(*unit);
    if (old && grp && old == grp) { return; }
    leave_group(rt, unit);
    if (!grp) { return; }
    auto had_leader = leader_of(*grp) != nullptr;
    grp->push_back(std::make_shared<d_object>(unit));
    if (!had_leader) { grp->leader(std::make_shared<d_object>(unit)); }
    unit->group(std::make_shared<d_group>(grp));
}

void sqf::operators::units::on_unit_created(sqf::runtime::runtime& rt, const std::shared_ptr<object>& unit, const std::shared_ptr<group>& grp, float skill, const std::string& rank)
{
    if (!unit) { return; }
    auto& st = state(rt, *unit);
    st.skill = clamp01(skill);
    st.rank = to_upper(rank);
    join_group(rt, unit, grp);
}

void sqf::operators::units::mark_agent(sqf::runtime::runtime& rt, const std::shared_ptr<object>& agent)
{
    if (agent) { state(rt, *agent).agent = true; }
}

bool sqf::operators::units::is_agent(sqf::runtime::runtime& rt, const object& obj)
{
    auto it = store(rt).objects.find(obj.netid());
    return it != store(rt).objects.end() && it->second.agent;
}

float sqf::operators::units::owner_of(sqf::runtime::runtime& rt, const object& obj)
{
    auto it = store(rt).objects.find(obj.netid());
    if (it != store(rt).objects.end() && it->second.owner.has_value()) { return *it->second.owner; }
    // No network in this single-process VM - every object is owned by the
    // one machine running it; 2 is the server/creator id Arma uses.
    return 2.0f;
}

void sqf::operators::units::on_damage_set(sqf::runtime::runtime& rt, object& obj)
{
    // Hitpoints not built yet take the overall damage when they are.
    auto it = store(rt).objects.find(obj.netid());
    if (it == store(rt).objects.end() || !it->second.hitpoints_initialized) { return; }
    for (auto& h : it->second.hitpoints) { h.damage = obj.damage(); }
}

namespace
{
    d_side::side side_enum_of(runtime& rt, const std::shared_ptr<object>& obj)
    {
        if (!obj) { return d_side::side::Empty; }
        if (obj->is_vehicle())
        {
            auto& st = state(rt, *obj);
            if (st.trigger.is_trigger && st.trigger.side.has_value()) { return *st.trigger.side; }
            auto cmdr = effective_commander(rt, *obj);
            if (cmdr && cmdr != obj) { return side_enum_of(rt, cmdr); }
            // Empty vehicles (and props) report civilian side, as in Arma.
            return d_side::side::Civilian;
        }
        // Dead units and captives are civilian for side (the group keeps its side).
        if (!obj->alive() || obj->captive()) { return d_side::side::Civilian; }
        auto grp = group_of(*obj);
        if (grp) { return grp->side(); }
        return d_side::side::Civilian;
    }
}

value sqf::operators::units::side_of(sqf::runtime::runtime& rt, value::cref v)
{
    auto obj = obj_of(v);
    if (!obj)
    {
        // side objNull is civilian in Arma.
        return std::make_shared<d_side>(d_side::side::Civilian);
    }
    return std::make_shared<d_side>(side_enum_of(rt, obj));
}

namespace
{
    const std::array<const char*, 18> ai_features = {
        "TARGET", "AUTOTARGET", "MOVE", "ANIM", "TEAMSWITCH", "FSM", "WEAPONAIM", "AIMINGERROR", "SUPPRESSION",
        "CHECKVISIBLE", "COVER", "AUTOCOMBAT", "PATH", "MINEDETECTION", "NVG", "LIGHTS", "RADIOPROTOCOL", "FIREWEAPON"
    };
}

value sqf::operators::units::disable_ai(sqf::runtime::runtime& rt, value::cref left, value::cref right)
{
    auto obj = obj_of(left);
    if (!obj)
    {
        warn_null(rt);
        return {};
    }
    auto feature = to_upper(str_of(right));
    if (feature == "ALL")
    {
        for (auto f : ai_features) { obj->disable_ai(f); }
        return {};
    }
    obj->disable_ai(feature);
    return {};
}

namespace
{
    // ======================================================= groups & units

    /// <summary>
    /// The group a command given to an object acts on, as group returns it:
    /// a unit's own group, for a vehicle the group of its effective commander.
    /// </summary>
    std::shared_ptr<group> group_of_any(runtime& rt, const std::shared_ptr<object>& obj)
    {
        if (!obj) { return {}; }
        if (obj->is_vehicle())
        {
            auto cmdr = effective_commander(rt, *obj);
            if (cmdr && cmdr != obj) { return group_of(*cmdr); }
            return {};
        }
        return group_of(*obj);
    }

    value group_object(runtime& rt, value::cref right)
    {
        return grp_value(group_of_any(rt, obj_of(right)));
    }

    value leader_group(runtime& rt, value::cref right)
    {
        auto grp = grp_of(right);
        if (!grp) { return obj_value({}); }
        return obj_value(leader_of(*grp));
    }

    value leader_object(runtime& rt, value::cref right)
    {
        auto grp = grp_of(group_object(rt, right));
        if (!grp) { return obj_value({}); }
        return obj_value(leader_of(*grp));
    }

    value local_object(runtime& rt, value::cref right)
    {
        // Everything is local to the one machine running this VM.
        return obj_of(right) != nullptr;
    }
    value local_group(runtime& rt, value::cref right)
    {
        return grp_of(right) != nullptr;
    }

    std::string default_name(runtime& rt, const object& obj)
    {
        auto player = rt.storage<object::object_storage>().player();
        if (player && player.get() == &obj) { return "SQF-VM"; }
        std::stringstream sstream;
        sstream << "Unit " << obj.netid();
        return sstream.str();
    }

    value name_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return "Error: No vehicle"s; }
        if (obj->is_vehicle())
        {
            auto cmdr = effective_commander(rt, *obj);
            if (!cmdr || cmdr == obj) { return "Error: No unit"s; }
            obj = cmdr;
        }
        auto& st = state(rt, *obj);
        return st.name.has_value() ? *st.name : default_name(rt, *obj);
    }

    value setname_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).name = str_of(right);
        return {};
    }
    value setname_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto arr = right.data<d_array>();
        // [fullName, firstName, lastName] - name returns the full name.
        if (arr->size() < 1 || !arr->at(0).is<t_string>())
        {
            rt.__logmsg(err::ExpectedArrayTypeMissmatchWeak(diag(rt), 0, t_string(), arr->size() < 1 ? type(t_nothing()) : arr->at(0).type()));
            return {};
        }
        state(rt, *obj).name = str_of(arr->at(0));
        return {};
    }

    void join_impl(runtime& rt, value::cref left, value::cref right)
    {
        auto units = objects_of(left);
        std::shared_ptr<group> target;
        bool to_null = false;
        if (right.is<t_group>())
        {
            target = grp_of(right);
            to_null = !target;
        }
        else if (auto o = obj_of(right))
        {
            target = group_of(*o);
            to_null = !target;
        }
        else
        {
            to_null = true;
        }
        for (auto& unit : units)
        {
            if (!is_unit(*unit))
            {
                rt.__logmsg(err::ExpectedUnitWeak(diag(rt)));
                continue;
            }
            if (to_null)
            {
                // [unit] join grpNull: the unit leaves its group and becomes
                // the leader of a new group of the same side.
                auto old = group_of(*unit);
                auto side = old ? old->side() : d_side::side::Civilian;
                auto grp = group::create(rt);
                grp->side(side);
                sqf::operators::units::join_group(rt, unit, grp);
            }
            else
            {
                sqf::operators::units::join_group(rt, unit, target);
            }
        }
    }
    value join_any_any(runtime& rt, value::cref left, value::cref right) { join_impl(rt, left, right); return {}; }

    value setleader_group_object(runtime& rt, value::cref left, value::cref right)
    {
        auto grp = grp_of(left);
        auto unit = obj_of(right);
        if (!grp || !unit) { warn_null(rt); return {}; }
        if (group_of(*unit) != grp)
        {
            rt.__logmsg(err::GroupLeaderNotPartOfGroup(diag(rt)));
            return {};
        }
        grp->leader(std::make_shared<d_object>(unit));
        return {};
    }

    value creategroup_array(runtime& rt, value::cref right)
    {
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 2>{ t_side(), t_boolean() }, 1)) { return grp_value({}); }
        auto grp = group::create(rt);
        grp->side(arr->at(0).data<d_side>()->value());
        state(rt, *grp).delete_when_empty = arr->size() > 1 && arr->at(1).data<d_boolean, bool>();
        return grp_value(grp);
    }

    value deletegroupwhenempty_group_boolean(runtime& rt, value::cref left, value::cref right)
    {
        auto grp = grp_of(left);
        if (!grp) { warn_null(rt); return {}; }
        state(rt, *grp).delete_when_empty = bool_of(right);
        return {};
    }
    value isgroupdeletedwhenempty_group(runtime& rt, value::cref right)
    {
        auto grp = grp_of(right);
        if (!grp) { return false; }
        return state(rt, *grp).delete_when_empty;
    }

    value allgroups_(runtime& rt)
    {
        std::vector<std::shared_ptr<group>> all(rt.storage<group::group_storage>().begin(), rt.storage<group::group_storage>().end());
        // group_storage reorders on erase; netid order is creation order.
        std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a->netid() < b->netid(); });
        std::vector<value> out;
        for (auto& g : all) { out.push_back(grp_value(g)); }
        return out;
    }
    value groups_side(runtime& rt, value::cref right)
    {
        auto side = right.data<d_side>()->value();
        auto all = allgroups_(rt).data<d_array>();
        std::vector<value> out;
        for (auto& it : *all) { if (grp_of(it)->side() == side) { out.push_back(it); } }
        return out;
    }
    value units_side(runtime& rt, value::cref right)
    {
        auto side = right.data<d_side>()->value();
        std::vector<value> out;
        for (auto& o : rt.storage<object::object_storage>())
        {
            if (o->is_vehicle() || !o->alive() || sqf::operators::units::is_agent(rt, *o)) { continue; }
            if (side_enum_of(rt, o) == side) { out.push_back(obj_value(o)); }
        }
        return out;
    }

    std::shared_ptr<object> live_player(runtime& rt)
    {
        auto p = rt.storage<object::object_storage>().player();
        if (p && p->alive()) { return p; }
        return {};
    }
    value allplayers_(runtime& rt)
    {
        // The VM's player object is the only player; like Arma, a dead player
        // drops out of allPlayers.
        std::vector<value> out;
        if (auto p = live_player(rt)) { out.push_back(obj_value(p)); }
        return out;
    }
    value playerside_(runtime& rt)
    {
        auto p = rt.storage<object::object_storage>().player();
        if (p)
        {
            if (auto g = group_of(*p)) { return std::make_shared<d_side>(g->side()); }
        }
        return std::make_shared<d_side>(d_side::side::Unknown);
    }
    value selectplayer_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { warn_null(rt); return {}; }
        if (obj->is_vehicle()) { rt.__logmsg(err::ExpectedUnitWeak(diag(rt))); return {}; }
        rt.storage<object::object_storage>().player(obj);
        return {};
    }

    value alldead_(runtime& rt)
    {
        std::vector<value> out;
        for (auto& o : rt.storage<object::object_storage>()) { if (!o->alive()) { out.push_back(obj_value(o)); } }
        return out;
    }
    value alldeadmen_(runtime& rt)
    {
        std::vector<value> out;
        for (auto& o : rt.storage<object::object_storage>()) { if (!o->alive() && !o->is_vehicle()) { out.push_back(obj_value(o)); } }
        return out;
    }
    value agents_(runtime& rt)
    {
        // There is no TEAM_MEMBER type in this VM: agents returns the agent
        // objects themselves and agent passes an object through, so the
        // usual "agents apply { agent _x }" idiom yields the agent objects.
        std::vector<value> out;
        for (auto& o : rt.storage<object::object_storage>()) { if (sqf::operators::units::is_agent(rt, *o)) { out.push_back(obj_value(o)); } }
        return out;
    }
    value agent_object(runtime& rt, value::cref right) { return right; }
    value isagent_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        return obj && sqf::operators::units::is_agent(rt, *obj);
    }

    value cursorobject_(runtime& rt)
    {
        // Nothing is being looked at - there is no camera or screen.
        return obj_value({});
    }
    value profilename_(runtime& rt) { return "SQF-VM"s; }

    // ============================================================= sessions

    std::optional<value> remote_exec_marker(runtime& rt)
    {
        auto& ctx = rt.context_active();
        for (auto it = ctx.frames_rbegin(); it != ctx.frames_rend(); ++it)
        {
            if (it->contains(sqf::operators::units::remote_exec_marker)) { return it->at(sqf::operators::units::remote_exec_marker); }
        }
        return std::nullopt;
    }
    value isremoteexecuted_(runtime& rt) { return remote_exec_marker(rt).has_value(); }
    value isremoteexecutedjip_(runtime& rt)
    {
        // Nothing ever runs from a JIP queue: no client can join later.
        return false;
    }
    value remoteexecutedowner_(runtime& rt)
    {
        auto m = remote_exec_marker(rt);
        if (!m.has_value()) { return 0.0f; }
        return num_of(*m, 0);
    }
    value ismultiplayersolo_(runtime& rt) { return false; }
    value briefingname_(runtime& rt) { return "SQF-VM"s; }
    value diag_fps_(runtime& rt)
    {
        // Nothing renders frames; report a fixed, plausible rate.
        return 50.0f;
    }
    value diag_activesqfscripts_(runtime& rt)
    {
        // [scriptName, fileName, isRunning, currentLine] for every scheduled script.
        std::vector<value> out;
        for (auto it = rt.context_begin(); it != rt.context_end(); ++it)
        {
            auto& ctx = **it;
            if (!ctx.can_suspend() || ctx.empty()) { continue; }
            auto info = ctx.current_frame().diag_info_from_position();
            out.push_back(std::vector<value>{ ctx.name(), info.path.physical, !ctx.suspended(), (float)info.line });
        }
        return out;
    }
    value servercommandavailable_string(runtime& rt, value::cref right)
    {
        // No multiplayer session, so no server commands (#kick, #logout, ...).
        return false;
    }
    value admin_scalar(runtime& rt, value::cref right)
    {
        // 0 = not an admin: there is no multiplayer session to administrate.
        return 0.0f;
    }
    value saveprofilenamespace_(runtime& rt) { return {}; }
    value getdlcs_scalar(runtime& rt, value::cref right)
    {
        // No DLC data is loaded in this headless engine.
        return std::vector<value>{};
    }
    value modparams_array(runtime& rt, value::cref right)
    {
        // No mod is loaded, so every lookup is for an unknown mod.
        return std::vector<value>{};
    }
    value configsourcelist_any(runtime& rt, value::cref right)
    {
        // Configs here are not loaded from addons/mods, so none is the source.
        return std::vector<value>{};
    }
    value savegame_(runtime& rt) { session(rt).saves++; return {}; }
    value loadgame_(runtime& rt) { return {}; }
    value settimemultiplier_scalar(runtime& rt, value::cref right)
    {
        auto f = num_of(right, 1);
        session(rt).time_multiplier = f < 0.1f ? 0.1f : f > 120 ? 120 : f;
        return {};
    }
    value timemultiplier_(runtime& rt) { return session(rt).time_multiplier; }
}

namespace
{
    // ============================================================ AI state

    const std::initializer_list<const char*> behaviours = { "CARELESS", "SAFE", "AWARE", "COMBAT", "STEALTH" };
    const std::initializer_list<const char*> combat_modes = { "BLUE", "GREEN", "WHITE", "YELLOW", "RED" };
    const std::initializer_list<const char*> formations = { "COLUMN", "STAG COLUMN", "WEDGE", "ECH LEFT", "ECH RIGHT", "VEE", "LINE", "FILE", "DIAMOND" };
    const std::initializer_list<const char*> speed_modes = { "LIMITED", "NORMAL", "FULL" };

    bool valid_mode(runtime& rt, const std::string& cmd, const std::string& mode, std::initializer_list<const char*> allowed)
    {
        if (one_of(mode, allowed)) { return true; }
        warn(rt, cmd, "Unknown mode '" + mode + "', ignored.");
        return false;
    }

    // Behaviour: a group value plus an optional per-unit override. Setting it
    // on a group also resets the overrides of its current members. Setting it
    // on a unit sets it on every unit of that unit's group, but not on the
    // group itself (BIKI: "the entire group will be affected"); only a
    // groupless unit changes alone.
    value setbehaviour_group(runtime& rt, value::cref left, value::cref right)
    {
        auto grp = grp_of(left);
        if (!grp) { warn_null(rt); return {}; }
        auto mode = to_upper(str_of(right));
        if (!valid_mode(rt, "setBehaviour", mode, behaviours)) { return {}; }
        state(rt, *grp).behaviour = mode;
        for (auto& it : *grp) { if (!it->is_null()) { state(rt, *it->value()).behaviour.clear(); } }
        return {};
    }
    value setbehaviour_object(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto mode = to_upper(str_of(right));
        if (!valid_mode(rt, "setBehaviour", mode, behaviours)) { return {}; }
        if (auto grp = group_of_any(rt, obj))
        {
            for (auto& it : *grp) { if (!it->is_null()) { state(rt, *it->value()).behaviour = mode; } }
            return {};
        }
        state(rt, *obj).behaviour = mode;
        return {};
    }
    value behaviour_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return "ERROR"s; }
        auto& st = state(rt, *obj);
        if (!st.behaviour.empty()) { return st.behaviour; }
        if (auto grp = group_of(*obj)) { return state(rt, *grp).behaviour; }
        return "AWARE"s;
    }

    // combatMode/formation/speedMode are group properties: the unit forms
    // act on the unit's group (or on the unit itself while it has none).
    enum class group_mode { combat, formation, speed };
    std::string& mode_ref(runtime& rt, group_state& gs, group_mode m)
    {
        switch (m)
        {
        case group_mode::combat: return gs.combat_mode;
        case group_mode::formation: return gs.formation;
        default: return gs.speed_mode;
        }
    }
    std::string& mode_ref(runtime& rt, object_state& os, group_mode m)
    {
        switch (m)
        {
        case group_mode::combat: return os.combat_mode;
        case group_mode::formation: return os.formation;
        default: return os.speed_mode;
        }
    }
    const char* mode_default(group_mode m)
    {
        switch (m)
        {
        case group_mode::combat: return "YELLOW";
        case group_mode::formation: return "WEDGE";
        default: return "NORMAL";
        }
    }
    template<group_mode M>
    value setmode_any(runtime& rt, value::cref left, value::cref right)
    {
        static const char* names[] = { "setCombatMode", "setFormation", "setSpeedMode" };
        auto mode = to_upper(str_of(right));
        if (!valid_mode(rt, names[(int)M], mode, M == group_mode::combat ? combat_modes : M == group_mode::formation ? formations : speed_modes)) { return {}; }
        std::shared_ptr<group> grp = grp_of(left);
        if (!grp)
        {
            auto obj = obj_of(left);
            if (!obj) { warn_null(rt); return {}; }
            grp = group_of(*obj);
            if (!grp) { mode_ref(rt, state(rt, *obj), M) = mode; return {}; }
        }
        mode_ref(rt, state(rt, *grp), M) = mode;
        return {};
    }
    template<group_mode M>
    value getmode_any(runtime& rt, value::cref right)
    {
        std::shared_ptr<group> grp = grp_of(right);
        if (!grp)
        {
            auto obj = obj_of(right);
            if (!obj) { return "ERROR"s; }
            grp = group_of(*obj);
            if (!grp)
            {
                auto& s = mode_ref(rt, state(rt, *obj), M);
                return s.empty() ? std::string(mode_default(M)) : s;
            }
        }
        return mode_ref(rt, state(rt, *grp), M);
    }

    value setformdir_any(runtime& rt, value::cref left, value::cref right)
    {
        std::shared_ptr<group> grp = grp_of(left);
        if (!grp) { if (auto o = obj_of(left)) { grp = group_of(*o); } }
        if (grp) { state(rt, *grp).form_dir = num_of(right); }
        return {};
    }

    /// <summary>
    /// Group of a "Group or Object" target of a group order: the group itself,
    /// or the group a unit (a vehicle: its effective commander) is in. objNull,
    /// grpNull and groupless units get a warning and nullptr.
    /// </summary>
    std::shared_ptr<group> order_target_group(runtime& rt, const std::string& cmd, value::cref target)
    {
        if (auto grp = grp_of(target)) { return grp; }
        auto obj = obj_of(target);
        if (!obj) { warn_null(rt); return {}; }
        auto grp = group_of_any(rt, obj);
        if (!grp) { warn(rt, cmd, "The unit has no group, ignored."); }
        return grp;
    }

    // enableGunLights: the group's gun light mode, a unit meaning its group.
    // Stored only: there is no AI to switch lights on or off, and Arma has no
    // command that reads the mode back. The pre-Arma 3 Boolean form maps to
    // ForceOn/ForceOff.
    value enablegunlights_any(runtime& rt, value::cref left, value::cref right)
    {
        std::string mode;
        if (right.is<t_boolean>())
        {
            mode = bool_of(right) ? "ForceOn" : "ForceOff";
        }
        else
        {
            auto upper = to_upper(str_of(right));
            if (upper == "AUTO") { mode = "Auto"; }
            else if (upper == "FORCEON") { mode = "ForceOn"; }
            else if (upper == "FORCEOFF") { mode = "ForceOff"; }
            else { warn(rt, "enableGunLights", "Unknown mode '" + str_of(right) + "', ignored."); return {}; }
        }
        if (auto grp = order_target_group(rt, "enableGunLights", left)) { state(rt, *grp).gun_lights = mode; }
        return {};
    }

    // --------------------------------------------------------------- skill
    const std::initializer_list<const char*> sub_skills = {
        "AIMINGACCURACY", "AIMINGSHAKE", "AIMINGSPEED", "ENDURANCE", "SPOTDISTANCE", "SPOTTIME", "COURAGE", "RELOADSPEED", "COMMANDING", "GENERAL"
    };
    value setskill_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto& st = state(rt, *obj);
        // The plain number form sets the general skill, which all sub-skills follow.
        st.skill = clamp01(num_of(right));
        st.sub_skills.clear();
        return {};
    }
    value setskill_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 2>{ t_string(), t_scalar() })) { return {}; }
        auto name = to_upper(str_of(arr->at(0)));
        if (!one_of(name, sub_skills)) { warn(rt, "setSkill", "Unknown skill '" + str_of(arr->at(0)) + "', ignored."); return {}; }
        auto val = clamp01(num_of(arr->at(1)));
        auto& st = state(rt, *obj);
        if (name == "GENERAL") { st.skill = val; return {}; }
        auto it = std::find_if(st.sub_skills.begin(), st.sub_skills.end(), [&](const auto& p) { return p.first == name; });
        if (it != st.sub_skills.end()) { it->second = val; }
        else { st.sub_skills.push_back({ name, val }); }
        return {};
    }
    value skill_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return 0.0f; }
        return state(rt, *obj).skill;
    }
    value skill_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return 0.0f; }
        auto& st = state(rt, *obj);
        auto name = to_upper(str_of(right));
        auto it = std::find_if(st.sub_skills.begin(), st.sub_skills.end(), [&](const auto& p) { return p.first == name; });
        return it != st.sub_skills.end() ? it->second : st.skill;
    }
    // ---------------------------------------------------------- AI features
    value enableai_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto feature = to_upper(str_of(right));
        if (feature == "ALL")
        {
            for (auto f : ai_features) { obj->enable_ai(f); }
            obj->enable_ai("ALL");
            return {};
        }
        obj->enable_ai(feature);
        return {};
    }
    value checkaifeature_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return false; }
        auto feature = to_upper(str_of(right));
        return !obj->ai_disabled(feature);
    }
    value checkaifeature_string(runtime& rt, value::cref right)
    {
        // The global (mission-wide) form: nothing disables features globally.
        return true;
    }

    // ------------------------------------------------------ unit pos/speed
    value setunitpos_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto mode = to_upper(str_of(right));
        if (!valid_mode(rt, "setUnitPos", mode, { "UP", "DOWN", "MIDDLE", "AUTO" })) { return {}; }
        state(rt, *obj).unit_pos = mode;
        return {};
    }
    value unitpos_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return ""s; }
        auto& p = state(rt, *obj).unit_pos;
        if (p == "UP") { return "Up"s; }
        if (p == "DOWN") { return "Down"s; }
        if (p == "MIDDLE") { return "Middle"s; }
        return "Auto"s;
    }
    value forcespeed_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).force_speed = num_of(right, -1);
        return {};
    }
    value limitspeed_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).limit_speed = num_of(right, -1);
        return {};
    }
    value getspeed_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return 0.0f; }
        auto mode = to_upper(str_of(right));
        // No CfgVehicles speeds are simulated: fixed typical values in m/s -
        // infantry walk/jog/sprint, a generic ground vehicle otherwise.
        if (!obj->is_vehicle())
        {
            if (mode == "SLOW") { return 1.4f; }
            if (mode == "FAST") { return 5.3f; }
            return 3.3f;
        }
        if (mode == "SLOW") { return 8.3f; }
        if (mode == "FAST") { return 27.8f; }
        return 16.7f;
    }
    value forcewalk_object_boolean(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).force_walk = bool_of(right);
        return {};
    }
    value isforcedwalk_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        return obj ? state(rt, *obj).force_walk : false;
    }
    value allowfleeing_any(runtime& rt, value::cref left, value::cref right)
    {
        auto courage = clamp01(num_of(right));
        if (auto grp = grp_of(left)) { state(rt, *grp).fleeing = courage; return {}; }
        if (auto obj = obj_of(left)) { state(rt, *obj).fleeing = courage; return {}; }
        warn_null(rt);
        return {};
    }
    value fleeing_object(runtime& rt, value::cref right)
    {
        // There is no AI morale simulation, so nobody is ever fleeing.
        return false;
    }
    value stop_object_boolean(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).stopped = bool_of(right);
        return {};
    }
    value stopped_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        return obj ? state(rt, *obj).stopped : false;
    }

    // ----------------------------------------------------- captive/damage
    value setcaptive_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto num = num_of(right);
        obj->captive(num != 0);
        state(rt, *obj).captive_num = num;
        return {};
    }
    value captive_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        return obj ? obj->captive() : false;
    }
    value captivenum_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return 0.0f; }
        auto& st = state(rt, *obj);
        // The number form's value survives as long as the boolean form did not
        // change the captive state since.
        if (st.captive_num.has_value() && ((*st.captive_num != 0) == obj->captive())) { return *st.captive_num; }
        return obj->captive() ? 1.0f : 0.0f;
    }
    value isdamageallowed_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        return obj ? obj->allow_damage() : false;
    }

    // ---------------------------------------------------------------- rank
    const std::initializer_list<const char*> ranks = { "PRIVATE", "CORPORAL", "SERGEANT", "LIEUTENANT", "CAPTAIN", "MAJOR", "COLONEL" };
    value setunitrank_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto r = to_upper(str_of(right));
        if (!valid_mode(rt, "setUnitRank", r, ranks)) { return {}; }
        state(rt, *obj).rank = r;
        return {};
    }
    value rank_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return ""s; }
        return state(rt, *obj).rank;
    }
    value rankid_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return -1.0f; }
        auto& r = state(rt, *obj).rank;
        float i = 0;
        for (auto it : ranks) { if (r == it) { return i; } i++; }
        return 0.0f;
    }

    // ------------------------------------------------- stance/life/animation
    value stance_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return ""s; }
        if (obj->is_vehicle() || parent_of(*obj)) { return "UNDEFINED"s; }
        auto& p = state(rt, *obj).unit_pos;
        if (p == "DOWN") { return "PRONE"s; }
        if (p == "MIDDLE") { return "CROUCH"s; }
        return "STAND"s;
    }
    value lifestate_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return ""s; }
        if (!obj->alive()) { return "DEAD"s; }
        if (state(rt, *obj).unconscious) { return "INCAPACITATED"s; }
        if (obj->damage() > 0.1f) { return "INJURED"s; }
        return "HEALTHY"s;
    }
    value setunconscious_object_boolean(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).unconscious = bool_of(right);
        return {};
    }
    value incapacitatedstate_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj || !state(rt, *obj).unconscious) { return ""s; }
        return "UNCONSCIOUS"s;
    }
    value animationstate_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return ""s; }
        auto& st = state(rt, *obj);
        if (!st.move.empty()) { return st.move; }
        if (obj->is_vehicle()) { return ""s; }
        // Arma's unarmed standing idle.
        return "amovpercmstpsnonwnondnon"s;
    }
    // No animation is played: the move becomes the current animation state
    // right away (playMove's queueing/blending has nothing to wait for).
    value setmove_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).move = to_lower(str_of(right));
        return {};
    }
    value switchmove_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto arr = right.data<d_array>();
        if (arr->size() < 1 || !arr->at(0).is<t_string>())
        {
            rt.__logmsg(err::ExpectedArrayTypeMissmatchWeak(diag(rt), 0, t_string(), arr->size() < 1 ? type(t_nothing()) : arr->at(0).type()));
            return {};
        }
        return setmove_object_string(rt, left, arr->at(0));
    }
    value setaction_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).action = str_of(right);
        return {};
    }

    // ----------------------------------------------------------- knowledge
    // Knowledge only comes from reveal - there are no sensors. A group's
    // knowledge is shared by its units: revealing to a unit also informs its
    // group, revealing to a group informs all of its units.
    void reveal_to(std::vector<knowledge_entry>& list, const std::shared_ptr<object>& target, float value, float now)
    {
        auto it = std::find_if(list.begin(), list.end(), [&](const knowledge_entry& k) { return k.target.lock() == target; });
        if (it == list.end())
        {
            // Knowledge of deleted targets is never read again.
            list.erase(std::remove_if(list.begin(), list.end(), [](const knowledge_entry& k) { return k.target.expired(); }), list.end());
            list.push_back({ target, value, now });
            return;
        }
        it->knows_about = std::max(it->knows_about, value);
        it->last_seen = now;
    }
    void forget_in(std::vector<knowledge_entry>& list, const std::shared_ptr<object>& target)
    {
        list.erase(std::remove_if(list.begin(), list.end(), [&](const knowledge_entry& k) { auto t = k.target.lock(); return !t || t == target; }), list.end());
    }
    const knowledge_entry* find_in(const std::vector<knowledge_entry>& list, const std::shared_ptr<object>& target)
    {
        auto it = std::find_if(list.begin(), list.end(), [&](const knowledge_entry& k) { return k.target.lock() == target; });
        return it == list.end() ? nullptr : &*it;
    }

    value reveal_any(runtime& rt, value::cref left, value::cref right)
    {
        std::shared_ptr<object> target;
        float accuracy = 1.5f;
        if (auto arr = right.data_try<d_array>())
        {
            if (arr->size() < 1) { rt.__logmsg(err::ExpectedMinimumArraySizeMissmatchWeak(diag(rt), 1, 0)); return {}; }
            target = obj_of(arr->at(0));
            if (arr->size() > 1) { accuracy = num_of(arr->at(1), accuracy); }
        }
        else
        {
            target = obj_of(right);
        }
        if (!target) { return {}; }
        accuracy = accuracy < 0 ? 0 : accuracy > 4 ? 4 : accuracy;
        auto now = mission_time(rt);
        if (auto grp = grp_of(left))
        {
            reveal_to(state(rt, *grp).knowledge, target, accuracy, now);
            for (auto& it : *grp) { if (!it->is_null()) { reveal_to(state(rt, *it->value()).knowledge, target, accuracy, now); } }
        }
        else if (auto obj = obj_of(left))
        {
            reveal_to(state(rt, *obj).knowledge, target, accuracy, now);
            if (auto g = group_of(*obj)) { reveal_to(state(rt, *g).knowledge, target, accuracy, now); }
        }
        return {};
    }
    value knowsabout_any_object(runtime& rt, value::cref left, value::cref right)
    {
        auto target = obj_of(right);
        if (!target) { return 0.0f; }
        const knowledge_entry* k = nullptr;
        if (auto grp = grp_of(left)) { k = find_in(state(rt, *grp).knowledge, target); }
        else if (auto obj = obj_of(left))
        {
            k = find_in(state(rt, *obj).knowledge, target);
            if (!k) { if (auto g = group_of(*obj)) { k = find_in(state(rt, *g).knowledge, target); } }
        }
        else if (left.is<t_side>())
        {
            float best = 0;
            auto side = left.data<d_side>()->value();
            for (auto& g : rt.storage<group::group_storage>())
            {
                if (g->side() != side) { continue; }
                if (auto kk = find_in(state(rt, *g).knowledge, target)) { best = std::max(best, kk->knows_about); }
            }
            return best;
        }
        return k ? k->knows_about : 0.0f;
    }
    value forgettarget_any_object(runtime& rt, value::cref left, value::cref right)
    {
        auto target = obj_of(right);
        if (!target) { return {}; }
        std::shared_ptr<group> grp = grp_of(left);
        if (!grp) { if (auto obj = obj_of(left)) { forget_in(state(rt, *obj).knowledge, target); grp = group_of(*obj); } }
        if (grp)
        {
            forget_in(state(rt, *grp).knowledge, target);
            for (auto& it : *grp) { if (!it->is_null()) { forget_in(state(rt, *it->value()).knowledge, target); } }
        }
        return {};
    }
    value targetknowledge_object_object(runtime& rt, value::cref left, value::cref right)
    {
        // [knownByGroup, knownByUnit, lastSeenByUnit, lastEndangeredByUnit, targetSide, positionError, targetPosition]
        auto obj = obj_of(left);
        auto target = obj_of(right);
        if (!obj || !target)
        {
            return std::vector<value>{ false, false, 0.0f, 0.0f, std::make_shared<d_side>(d_side::side::Unknown), 0.0f, vec3_value({}) };
        }
        auto ku = find_in(state(rt, *obj).knowledge, target);
        const knowledge_entry* kg = nullptr;
        if (auto g = group_of(*obj)) { kg = find_in(state(rt, *g).knowledge, target); }
        auto known = ku || kg;
        float last_seen = ku ? ku->last_seen : kg ? kg->last_seen : 0.0f;
        return std::vector<value>{
            kg != nullptr, ku != nullptr, last_seen, 0.0f,
            std::make_shared<d_side>(known ? side_enum_of(rt, target) : d_side::side::Unknown),
            0.0f, known ? vec3_value(target->position()) : vec3_value({})
        };
    }
    std::vector<knowledge_entry> known_of(runtime& rt, const std::shared_ptr<object>& obj)
    {
        std::vector<knowledge_entry> all = state(rt, *obj).knowledge;
        if (auto g = group_of(*obj))
        {
            for (auto& k : state(rt, *g).knowledge)
            {
                auto t = k.target.lock();
                if (t && !find_in(all, t)) { all.push_back(k); }
            }
        }
        all.erase(std::remove_if(all.begin(), all.end(), [](const knowledge_entry& k) { return k.target.expired(); }), all.end());
        return all;
    }
    bool is_enemy(runtime& rt, const std::shared_ptr<object>& self, const std::shared_ptr<object>& other)
    {
        auto a = side_enum_of(rt, self);
        auto b = side_enum_of(rt, other);
        // As in Arma: a getFriend value below 0.6 is hostile.
        return session(rt).friendship[a][b] < 0.6f;
    }
    value targets_object_array(runtime& rt, value::cref left, value::cref right)
    {
        // unit targets [enemyOnly, distance, sides, maxAge, alternateCenter]
        auto obj = obj_of(left);
        if (!obj) { return std::vector<value>{}; }
        auto arr = right.data<d_array>();
        bool enemy_only = arr->size() > 0 && bool_of(arr->at(0));
        float distance = arr->size() > 1 ? num_of(arr->at(1), 0) : 0;
        std::vector<d_side::side> sides;
        if (arr->size() > 2) { if (auto s = arr->at(2).data_try<d_array>()) { for (auto& it : *s) { if (auto ds = it.data_try<d_side>()) { sides.push_back(ds->value()); } } } }
        float max_age = arr->size() > 3 ? num_of(arr->at(3), 0) : 0;
        vec3 center = obj->position();
        if (arr->size() > 4) { if (auto c = position_of(rt, arr->at(4))) { center = *c; } }
        auto now = mission_time(rt);
        std::vector<value> out;
        for (auto& k : known_of(rt, obj))
        {
            auto t = k.target.lock();
            if (enemy_only && !is_enemy(rt, obj, t)) { continue; }
            if (distance > 0 && distance3d(center, t->position()) > distance) { continue; }
            if (!sides.empty() && std::find(sides.begin(), sides.end(), side_enum_of(rt, t)) == sides.end()) { continue; }
            if (max_age > 0 && now - k.last_seen > max_age) { continue; }
            out.push_back(obj_value(t));
        }
        return out;
    }
    value targetsquery_object_array(runtime& rt, value::cref left, value::cref right)
    {
        // unit targetsQuery [targetIgnore, targetSide, targetType, targetPosition, targetMaxAge]
        // -> [[accuracy, target, targetSide, targetType, targetPosition, targetAge], ...]
        auto obj = obj_of(left);
        if (!obj) { return std::vector<value>{}; }
        auto arr = right.data<d_array>();
        auto ignore = arr->size() > 0 ? obj_of(arr->at(0)) : nullptr;
        std::optional<d_side::side> side;
        if (arr->size() > 1) { if (auto ds = arr->at(1).data_try<d_side>()) { if (ds->value() != d_side::side::Unknown) { side = ds->value(); } } }
        float max_age = arr->size() > 4 ? num_of(arr->at(4), 0) : 0;
        auto now = mission_time(rt);
        std::vector<value> out;
        for (auto& k : known_of(rt, obj))
        {
            auto t = k.target.lock();
            if (t == ignore) { continue; }
            auto ts = side_enum_of(rt, t);
            if (side.has_value() && ts != *side) { continue; }
            if (max_age > 0 && now - k.last_seen > max_age) { continue; }
            out.push_back(std::vector<value>{ k.knows_about / 4.0f, obj_value(t), std::make_shared<d_side>(ts), t->type_name(), vec3_value(t->position()), now - k.last_seen });
        }
        return out;
    }

    // ------------------------------------------------------- order no-ops
    // There is no AI to carry orders out. They are accepted in every
    // argument form Arma takes and otherwise ignored.
    value order_noop_unary(runtime& rt, value::cref right) { return {}; }
    value order_noop_binary(runtime& rt, value::cref left, value::cref right) { return {}; }

    // setDestination only records the request (no path planning, nothing
    // moves); expectedDestination reads it back. Before any setDestination a
    // unit "does not plan" towards its own position.
    value setdestination_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 3>{ t_array(), t_string(), t_boolean() })) { return {}; }
        auto pos = position_of(rt, arr->at(0));
        if (!pos) { rt.__logmsg(err::ExpectedArrayTypeMissmatchWeak(diag(rt), 0, t_array(), arr->at(0).type())); return {}; }
        auto& st = state(rt, *obj);
        st.has_destination = true;
        st.destination = *pos;
        st.planning_mode = str_of(arr->at(1));
        st.force_replan = bool_of(arr->at(2));
        return {};
    }
    value expecteddestination_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return std::vector<value>{ vec3_value({ 0, 0, 0 }), "DoNotPlan"s, false }; }
        auto& st = state(rt, *obj);
        if (!st.has_destination) { return std::vector<value>{ vec3_value(obj->position()), "DoNotPlan"s, false }; }
        return std::vector<value>{ vec3_value(st.destination), st.planning_mode, st.force_replan };
    }
}

namespace
{
    // ======================================================= vehicles/crew
    //
    // Each vehicle gets a seat table: read from CfgVehicles (hasDriver,
    // transportSoldier, Turrets with primaryGunner/primaryObserver/
    // isPersonTurret) when its config is known, otherwise a generic layout
    // (driver, gunner [0], commander [0,0], 8 cargo seats). The seat table is
    // mirrored into the object's crew slots so the existing crew, driver,
    // gunner, commander, vehicle, objectParent and in commands agree with it.

    float cfg_num(const confignav& nav, const std::string& name, float def)
    {
        if (nav.empty()) { return def; }
        auto n = nav / name;
        if (n.empty()) { return def; }
        auto& v = n->value;
        if (auto sc = v.data_try<d_scalar>()) { return sc->value(); }
        if (auto b = v.data_try<d_boolean>()) { return b->value() ? 1.0f : 0.0f; }
        return def;
    }

    void add_config_turrets(const confignav& turrets, const std::vector<float>& prefix, std::vector<seat>& out, bool& gunner_taken, bool& commander_taken, int depth)
    {
        if (turrets.empty() || depth > 4 || !turrets.is_config_class()) { return; }
        auto container = turrets.to_container_ptr();
        float index = 0;
        for (size_t i = 0; i < container->size(); i++)
        {
            auto child = turrets.at(i);
            if (child.empty() || !child.is_config_class()) { continue; }
            auto path = prefix;
            path.push_back(index++);
            seat s;
            s.turret = path;
            auto primary_gunner = cfg_num(child, "primaryGunner", -1);
            auto primary_observer = cfg_num(child, "primaryObserver", -1);
            if (primary_gunner < 0 && primary_observer < 0)
            {
                // Bare configs without the CfgVehicles base classes: use the
                // usual layout of [0] as gunner and [0,0] as commander.
                primary_gunner = path == std::vector<float>{ 0 } ? 1.0f : 0.0f;
                primary_observer = path == std::vector<float>{ 0, 0 } ? 1.0f : 0.0f;
            }
            if (primary_gunner > 0 && !gunner_taken) { s.role = "gunner"; gunner_taken = true; }
            else if (primary_observer > 0 && !commander_taken) { s.role = "commander"; commander_taken = true; }
            else { s.role = "turret"; }
            // A commander seat can be an FFV turret too (Slammer UP), which
            // allTurrets [vehicle, false] leaves out.
            s.person_turret = cfg_num(child, "isPersonTurret", 0) > 0;
            s.create_ai = !s.person_turret && cfg_num(child, "hasGunner", 1) > 0 && cfg_num(child, "dontCreateAI", 0) <= 0;
            out.push_back(s);
            auto nested = child / "Turrets";
            add_config_turrets(nested, path, out, gunner_taken, commander_taken, depth + 1);
        }
    }

    std::vector<seat> make_layout(runtime& rt, const object& veh)
    {
        std::vector<seat> out;
        auto nav = veh.config().navigate(rt.confighost());
        if (!nav.empty() && nav.is_config_class())
        {
            if (cfg_num(nav, "hasDriver", 1) > 0)
            {
                seat s;
                s.role = "driver";
                s.create_ai = cfg_num(nav, "dontCreateAI", 0) <= 0;
                out.push_back(s);
            }
            bool gunner_taken = false, commander_taken = false;
            add_config_turrets(nav / "Turrets", {}, out, gunner_taken, commander_taken, 0);
            auto cargo = (int)cfg_num(nav, "transportSoldier", 0);
            for (int i = 0; i < cargo; i++) { seat s; s.role = "cargo"; s.cargo_index = i; out.push_back(s); }
            return out;
        }
        seat d; d.role = "driver"; d.create_ai = true; out.push_back(d);
        seat g; g.role = "gunner"; g.turret = { 0 }; g.create_ai = true; out.push_back(g);
        seat c; c.role = "commander"; c.turret = { 0, 0 }; c.create_ai = true; out.push_back(c);
        for (int i = 0; i < 8; i++) { seat s; s.role = "cargo"; s.cargo_index = i; out.push_back(s); }
        return out;
    }

    std::vector<seat>& seats_of(runtime& rt, const object& veh)
    {
        auto& st = state(rt, veh);
        if (!st.layout_initialized)
        {
            st.layout_initialized = true;
            if (veh.is_vehicle() && !st.trigger.is_trigger && !st.simple_object) { st.seats = make_layout(rt, veh); }
        }
        return st.seats;
    }

    void sync_crew(runtime& rt, object& veh)
    {
        auto driver = std::make_shared<d_object>();
        auto gunner = std::make_shared<d_object>();
        auto commander = std::make_shared<d_object>();
        std::vector<std::shared_ptr<d_object>> others;
        for (auto& s : seats_of(rt, veh))
        {
            auto u = s.unit.lock();
            if (!u) { continue; }
            auto d = std::make_shared<d_object>(u);
            if (s.role == "driver") { driver = d; }
            else if (s.role == "gunner") { gunner = d; }
            else if (s.role == "commander") { commander = d; }
            else { others.push_back(d); }
        }
        veh.set_crew(driver, gunner, commander, others);
    }

    seat* seat_of_unit(runtime& rt, const object& veh, const std::shared_ptr<object>& unit)
    {
        for (auto& s : seats_of(rt, veh)) { if (s.unit.lock() == unit) { return &s; } }
        return nullptr;
    }

    void assign_to(runtime& rt, const std::shared_ptr<object>& unit, const std::shared_ptr<object>& veh, const seat& s)
    {
        auto& st = state(rt, *unit);
        st.assigned_vehicle = veh;
        st.assigned_role = s.role;
        st.assigned_turret = s.turret;
        st.assigned_cargo_index = s.cargo_index;
    }
    void unassign(runtime& rt, const std::shared_ptr<object>& unit)
    {
        auto& st = state(rt, *unit);
        st.assigned_vehicle.reset();
        st.assigned_role.clear();
        st.assigned_turret.clear();
        st.assigned_cargo_index = -1;
    }

    /// <summary>
    /// Takes unit out of whatever seat it occupies; it ends up standing at the vehicle's position.
    /// </summary>
    void unseat(runtime& rt, const std::shared_ptr<object>& unit)
    {
        auto veh = parent_of(*unit);
        if (veh)
        {
            if (auto s = seat_of_unit(rt, *veh, unit)) { s->unit.reset(); }
            sync_crew(rt, *veh);
            unit->position(veh->position());
        }
        unit->parent_object(std::make_shared<d_object>());
    }

    /// <summary>
    /// Puts unit into seat s of veh; fails (false) if s is held by somebody else.
    /// Like Arma's moveIn* commands this ignores locks, and also assigns the unit to the seat.
    /// </summary>
    bool seat_unit(runtime& rt, const std::shared_ptr<object>& veh, seat& s, const std::shared_ptr<object>& unit)
    {
        auto holder = s.unit.lock();
        if (holder && holder != unit) { return false; }
        if (holder == unit) { return true; }
        auto copy = s;  // unseat below may touch the same seat table
        unseat(rt, unit);
        for (auto& it : seats_of(rt, *veh))
        {
            if (it.role == copy.role && it.cargo_index == copy.cargo_index && it.turret == copy.turret)
            {
                it.unit = unit;
                break;
            }
        }
        unit->parent_object(std::make_shared<d_object>(veh));
        unit->position(veh->position());
        sync_crew(rt, *veh);
        assign_to(rt, unit, veh, copy);
        return true;
    }

    bool check_crew_args(runtime& rt, const std::shared_ptr<object>& unit, const std::shared_ptr<object>& veh)
    {
        if (!unit || !veh) { warn_null(rt); return false; }
        if (unit->is_vehicle()) { rt.__logmsg(err::ExpectedUnitWeak(diag(rt))); return false; }
        if (!veh->is_vehicle()) { rt.__logmsg(err::ExpectedVehicleWeak(diag(rt))); return false; }
        return true;
    }

    seat* find_seat(runtime& rt, const object& veh, const std::string& role, int cargo_index = -1, const std::vector<float>* turret = nullptr, bool free_only = false)
    {
        for (auto& s : seats_of(rt, veh))
        {
            if (!role.empty() && s.role != role) { continue; }
            if (cargo_index >= 0 && s.cargo_index != cargo_index) { continue; }
            if (turret && s.turret != *turret) { continue; }
            if (free_only && !s.unit.expired()) { continue; }
            return &s;
        }
        return nullptr;
    }
    seat* find_turret_seat(runtime& rt, const object& veh, const std::vector<float>& path)
    {
        for (auto& s : seats_of(rt, veh)) { if (!s.turret.empty() && s.turret == path) { return &s; } }
        return nullptr;
    }
}

namespace
{
    std::shared_ptr<object> effective_commander(runtime& rt, const object& veh)
    {
        if (!veh.is_vehicle()) { return const_cast<object&>(veh).shared_from_this(); }
        for (auto role : { "commander", "gunner", "driver", "turret", "cargo" })
        {
            for (auto& s : seats_of(rt, veh))
            {
                if (s.role != role) { continue; }
                auto u = s.unit.lock();
                if (u && u->alive()) { return u; }
            }
        }
        return {};
    }

    value effectivecommander_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return obj_value({}); }
        return obj_value(effective_commander(rt, *obj));
    }

    template<int Kind> // 0 driver, 1 gunner, 2 commander
    value movein_role(runtime& rt, value::cref left, value::cref right)
    {
        auto unit = obj_of(left);
        auto veh = obj_of(right);
        if (!check_crew_args(rt, unit, veh)) { return {}; }
        static const char* roles[] = { "driver", "gunner", "commander" };
        auto s = find_seat(rt, *veh, roles[Kind]);
        if (!s || !seat_unit(rt, veh, *s, unit))
        {
            warn(rt, "moveIn", std::string("No free ") + roles[Kind] + " seat.");
        }
        return {};
    }
    value moveincargo_object_object(runtime& rt, value::cref left, value::cref right)
    {
        auto unit = obj_of(left);
        auto veh = obj_of(right);
        if (!check_crew_args(rt, unit, veh)) { return {}; }
        if (seat_of_unit(rt, *veh, unit)) { if (seat_of_unit(rt, *veh, unit)->role == "cargo") { return {}; } }
        auto s = find_seat(rt, *veh, "cargo", -1, nullptr, true);
        if (!s || !seat_unit(rt, veh, *s, unit)) { warn(rt, "moveInCargo", "No free cargo seat."); }
        return {};
    }
    value moveincargo_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto arr = right.data<d_array>();
        // [vehicle, cargoIndex, force]; force has no meaning here (moveIn* ignores locks anyway).
        if (!arr->check_type(rt, std::array<type, 3>{ t_object(), t_scalar(), t_boolean() }, 1)) { return {}; }
        if (arr->size() < 2 || num_of(arr->at(1)) < 0) { return moveincargo_object_object(rt, left, arr->at(0)); }
        auto unit = obj_of(left);
        auto veh = obj_of(arr->at(0));
        if (!check_crew_args(rt, unit, veh)) { return {}; }
        auto s = find_seat(rt, *veh, "cargo", (int)num_of(arr->at(1)));
        if (!s || !seat_unit(rt, veh, *s, unit)) { warn(rt, "moveInCargo", "Cargo seat does not exist or is taken."); }
        return {};
    }
    value moveinturret_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 2>{ t_object(), t_array() })) { return {}; }
        auto unit = obj_of(left);
        auto veh = obj_of(arr->at(0));
        if (!check_crew_args(rt, unit, veh)) { return {}; }
        auto path = path_of(arr->at(1));
        auto s = path ? find_turret_seat(rt, *veh, *path) : nullptr;
        if (!s || !seat_unit(rt, veh, *s, unit)) { warn(rt, "moveInTurret", "Turret does not exist or is taken."); }
        return {};
    }
    value moveinany_object_object(runtime& rt, value::cref left, value::cref right)
    {
        auto unit = obj_of(left);
        auto veh = obj_of(right);
        if (!check_crew_args(rt, unit, veh)) { return false; }
        if (seat_of_unit(rt, *veh, unit)) { return true; }
        // Unlike the other moveIn* commands this looks for a seat the unit may
        // take: a locked vehicle (lock 2/3) or a locked seat is skipped.
        if (state(rt, *veh).lock >= 2) { return false; }
        for (auto role : { "driver", "commander", "gunner", "turret", "cargo" })
        {
            for (auto& s : seats_of(rt, *veh))
            {
                if (s.role != role || s.locked || !s.unit.expired()) { continue; }
                if (seat_unit(rt, veh, s, unit)) { return true; }
            }
        }
        return false;
    }
    // createVehicleCrew fills every free seat marked create_ai: the driver
    // (hasDriver) and the non-FFV turrets (hasGunner), unless config
    // dontCreateAI says no; never cargo. The crewman class is the vehicle's
    // config crew; without one the usual crewman of the side. The driver
    // is a LIEUTENANT, the turret crew SERGEANTs, as in Arma.
    d_side::side vehicle_crew_side(runtime& rt, const object& veh)
    {
        switch (static_cast<int>(cfg_num(veh.config().navigate(rt.confighost()), "side", -1)))
        {
        case 0: return d_side::side::East;
        case 1: return d_side::side::West;
        case 2: return d_side::side::Guerilla;
        case 3: return d_side::side::Civilian;
        default: break;
        }
        // No config: Arma's class naming (B_ west, O_ east, I_ independent).
        auto type = to_upper(veh.type_name());
        if (type.rfind("B_", 0) == 0) { return d_side::side::West; }
        if (type.rfind("O_", 0) == 0) { return d_side::side::East; }
        if (type.rfind("I_", 0) == 0) { return d_side::side::Guerilla; }
        return d_side::side::Civilian;
    }
    std::string vehicle_crew_class(runtime& rt, const object& veh, d_side::side side)
    {
        auto nav = veh.config().navigate(rt.confighost());
        auto entry = nav.empty() ? nav : nav / "crew";
        if (!entry.empty())
        {
            if (auto str = entry->value.data_try<d_string>(); str && !str->value().empty()) { return std::string(str->value()); }
        }
        switch (side)
        {
        case d_side::side::West: return "B_crew_F";
        case d_side::side::East: return "O_crew_F";
        case d_side::side::Guerilla: return "I_crew_F";
        default: return "C_man_1";
        }
    }
    // Crews the free seats into grp (a new group of the given side when
    // null). Returns the group, or null when no seat needed crew.
    std::shared_ptr<group> create_vehicle_crew(runtime& rt, const std::shared_ptr<object>& veh, std::shared_ptr<group> grp, d_side::side side)
    {
        std::vector<size_t> free;
        auto& seats = seats_of(rt, *veh);
        for (size_t i = 0; i < seats.size(); ++i) { if (seats[i].create_ai && seats[i].unit.expired()) { free.push_back(i); } }
        if (free.empty()) { return {}; }
        if (!grp)
        {
            grp = group::create(rt);
            grp->side(side);
        }
        auto cls = vehicle_crew_class(rt, *veh, grp->side());
        // Like createUnit, the class config is attached with classname checks on.
        config conf;
        auto cfgvehicles = rt.confighost().root() / "CfgVehicles";
        if (rt.configuration().enable_classname_check && !cfgvehicles.empty())
        {
            auto entry = cfgvehicles / cls;
            if (!entry.empty()) { conf = *entry; }
        }
        for (auto i : free)
        {
            auto unit = object::create(rt, conf, false, cls);
            unit->position(veh->position());
            sqf::operators::units::on_unit_created(rt, unit, grp, 0.5f, seats_of(rt, *veh)[i].role == "driver" ? "LIEUTENANT" : "SERGEANT");
            seat_unit(rt, veh, seats_of(rt, *veh)[i], unit);
        }
        return grp;
    }
    std::shared_ptr<object> crew_target(runtime& rt, value::cref v)
    {
        auto veh = obj_of(v);
        if (!veh) { warn_null(rt); return {}; }
        if (!veh->is_vehicle()) { rt.__logmsg(err::ExpectedVehicleWeak(diag(rt))); return {}; }
        return veh;
    }
    value createvehiclecrew_object(runtime& rt, value::cref right)
    {
        auto veh = crew_target(rt, right);
        if (!veh) { return grp_value({}); }
        // An occupied vehicle gets its missing crew in its own group.
        std::shared_ptr<group> existing;
        auto cmdr = effective_commander(rt, *veh);
        if (cmdr && cmdr != veh) { existing = group_of(*cmdr); }
        auto grp = create_vehicle_crew(rt, veh, existing, vehicle_crew_side(rt, *veh));
        return grp_value(grp ? grp : existing);
    }
    value createvehiclecrew_group_object(runtime& rt, value::cref left, value::cref right)
    {
        auto grp = grp_of(left);
        if (!grp) { warn_null(rt); return grp_value({}); }
        auto veh = crew_target(rt, right);
        if (!veh) { return grp_value({}); }
        return grp_value(create_vehicle_crew(rt, veh, grp, grp->side()));
    }
    value createvehiclecrew_side_object(runtime& rt, value::cref left, value::cref right)
    {
        auto veh = crew_target(rt, right);
        if (!veh) { return grp_value({}); }
        return grp_value(create_vehicle_crew(rt, veh, nullptr, left.data<d_side>()->value()));
    }
    value moveout_object(runtime& rt, value::cref right)
    {
        auto unit = obj_of(right);
        if (!unit) { warn_null(rt); return {}; }
        unseat(rt, unit);
        return {};
    }
    value dogetout_any(runtime& rt, value::cref right)
    {
        // Carried out at once - there is no AI to walk the unit out.
        for (auto& u : objects_of(right)) { if (!u->is_vehicle()) { unseat(rt, u); } }
        return {};
    }

    // ------------------------------------------------------------- assign
    template<int Kind> // 0 driver, 1 gunner, 2 commander, 3 cargo
    value assignas_role(runtime& rt, value::cref left, value::cref right)
    {
        auto unit = obj_of(left);
        auto veh = obj_of(right);
        if (!check_crew_args(rt, unit, veh)) { return {}; }
        static const char* roles[] = { "driver", "gunner", "commander", "cargo" };
        auto s = find_seat(rt, *veh, roles[Kind]);
        if (!s) { warn(rt, "assignAs", std::string("Vehicle has no ") + roles[Kind] + " seat."); return {}; }
        seat a = *s;
        if (Kind == 3) { a.cargo_index = -1; }
        assign_to(rt, unit, veh, a);
        return {};
    }
    value assignascargoindex_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 2>{ t_object(), t_scalar() })) { return {}; }
        auto unit = obj_of(left);
        auto veh = obj_of(arr->at(0));
        if (!check_crew_args(rt, unit, veh)) { return {}; }
        auto s = find_seat(rt, *veh, "cargo", (int)num_of(arr->at(1)));
        if (!s) { warn(rt, "assignAsCargoIndex", "Cargo seat does not exist."); return {}; }
        assign_to(rt, unit, veh, *s);
        return {};
    }
    value assignasturret_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 2>{ t_object(), t_array() })) { return {}; }
        auto unit = obj_of(left);
        auto veh = obj_of(arr->at(0));
        if (!check_crew_args(rt, unit, veh)) { return {}; }
        auto path = path_of(arr->at(1));
        auto s = path ? find_turret_seat(rt, *veh, *path) : nullptr;
        if (!s) { warn(rt, "assignAsTurret", "Turret does not exist."); return {}; }
        assign_to(rt, unit, veh, *s);
        return {};
    }
    value assignedvehicle_object(runtime& rt, value::cref right)
    {
        auto unit = obj_of(right);
        if (!unit) { return obj_value({}); }
        return obj_value(state(rt, *unit).assigned_vehicle.lock());
    }
    value assignedvehiclerole_object(runtime& rt, value::cref right)
    {
        auto unit = obj_of(right);
        if (!unit) { return std::vector<value>{}; }
        auto& st = state(rt, *unit);
        if (st.assigned_vehicle.expired() || st.assigned_role.empty()) { return std::vector<value>{}; }
        if (st.assigned_role == "driver") { return std::vector<value>{ "Driver"s }; }
        if (st.assigned_role == "cargo")
        {
            if (st.assigned_cargo_index >= 0) { return std::vector<value>{ "Cargo"s, (float)st.assigned_cargo_index }; }
            return std::vector<value>{ "Cargo"s };
        }
        return std::vector<value>{ "Turret"s, path_value(st.assigned_turret) };
    }
    std::vector<std::shared_ptr<object>> assigned_to(runtime& rt, const std::shared_ptr<object>& veh, const std::string& role)
    {
        std::vector<std::shared_ptr<object>> out;
        for (auto& o : rt.storage<object::object_storage>())
        {
            auto it = store(rt).objects.find(o->netid());
            if (it == store(rt).objects.end()) { continue; }
            if (it->second.assigned_vehicle.lock() == veh && it->second.assigned_role == role) { out.push_back(o); }
        }
        std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a->netid() < b->netid(); });
        return out;
    }
    template<int Kind> // 0 driver, 1 gunner, 2 commander
    value assigned_role_object(runtime& rt, value::cref right)
    {
        static const char* roles[] = { "driver", "gunner", "commander" };
        auto veh = obj_of(right);
        if (!veh) { return obj_value({}); }
        auto list = assigned_to(rt, veh, roles[Kind]);
        return obj_value(list.empty() ? nullptr : list.front());
    }
    value assignedcargo_object(runtime& rt, value::cref right)
    {
        auto veh = obj_of(right);
        std::vector<value> out;
        if (!veh) { return out; }
        for (auto& u : assigned_to(rt, veh, "cargo")) { out.push_back(obj_value(u)); }
        return out;
    }
    value unassignvehicle_object(runtime& rt, value::cref right)
    {
        // Only drops the assignment: the order to disembark that Arma's group
        // leader would then give is never simulated (see doGetOut/leaveVehicle).
        if (auto unit = obj_of(right)) { unassign(rt, unit); }
        return {};
    }
    value leavevehicle_any_object(runtime& rt, value::cref left, value::cref right)
    {
        auto veh = obj_of(right);
        if (!veh) { warn_null(rt); return {}; }
        if (auto grp = grp_of(left))
        {
            auto& vehicles = state(rt, *grp).vehicles;
            vehicles.erase(std::remove_if(vehicles.begin(), vehicles.end(), [&](const auto& w) { auto v = w.lock(); return !v || v == veh; }), vehicles.end());
        }
        for (auto& u : objects_of(left))
        {
            if (state(rt, *u).assigned_vehicle.lock() == veh) { unassign(rt, u); }
            if (parent_of(*u) == veh) { unseat(rt, u); }
        }
        return {};
    }
    value addvehicle_group_object(runtime& rt, value::cref left, value::cref right)
    {
        auto grp = grp_of(left);
        auto veh = obj_of(right);
        if (!grp || !veh) { warn_null(rt); return {}; }
        auto& vehicles = state(rt, *grp).vehicles;
        prune_expired(vehicles);
        if (std::find_if(vehicles.begin(), vehicles.end(), [&](const auto& w) { return w.lock() == veh; }) == vehicles.end()) { vehicles.push_back(veh); }
        return {};
    }
    value assignedvehicles_group(runtime& rt, value::cref right)
    {
        std::vector<value> out;
        auto grp = grp_of(right);
        if (!grp) { return out; }
        for (auto& w : state(rt, *grp).vehicles) { if (auto v = w.lock()) { out.push_back(obj_value(v)); } }
        return out;
    }
    value ordergetin_array_boolean(runtime& rt, value::cref left, value::cref right)
    {
        // Carried out at once: true seats each unit in its assigned seat (when
        // that seat is free), false takes each unit out of its assigned vehicle.
        bool in = bool_of(right);
        for (auto& u : objects_of(left))
        {
            auto& st = state(rt, *u);
            auto veh = st.assigned_vehicle.lock();
            if (!veh) { continue; }
            if (!in) { if (parent_of(*u) == veh) { unseat(rt, u); } continue; }
            if (parent_of(*u) == veh) { continue; }
            seat* s = nullptr;
            if (st.assigned_role == "cargo") { s = find_seat(rt, *veh, "cargo", st.assigned_cargo_index, nullptr, true); }
            else if (st.assigned_role == "driver") { s = find_seat(rt, *veh, "driver"); }
            else { s = find_turret_seat(rt, *veh, st.assigned_turret); }
            if (s) { seat_unit(rt, veh, *s, u); }
        }
        return {};
    }
    value allowgetin_array_boolean(runtime& rt, value::cref left, value::cref right)
    {
        for (auto& u : objects_of(left)) { state(rt, *u).allow_get_in = bool_of(right); }
        return {};
    }

    value fullcrew_impl(runtime& rt, const std::shared_ptr<object>& veh, const std::string& type, bool include_empty)
    {
        std::vector<value> out;
        if (!veh) { return out; }
        if (!veh->is_vehicle()) { return out; }
        auto want = to_lower(type);
        for (auto& s : seats_of(rt, *veh))
        {
            if (!want.empty() && s.role != want) { continue; }
            auto u = s.unit.lock();
            if (!u && !include_empty) { continue; }
            out.push_back(std::vector<value>{ obj_value(u), s.role, (float)s.cargo_index, path_value(s.turret), s.person_turret });
        }
        return out;
    }
    value fullcrew_object(runtime& rt, value::cref right) { return fullcrew_impl(rt, obj_of(right), "", false); }
    value fullcrew_array(runtime& rt, value::cref right)
    {
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 3>{ t_object(), t_string(), t_boolean() }, 1)) { return std::vector<value>{}; }
        return fullcrew_impl(rt, obj_of(arr->at(0)), arr->size() > 1 ? str_of(arr->at(1)) : "", arr->size() > 2 && bool_of(arr->at(2)));
    }
    // Turret paths of the vehicle's seat table (the one fullCrew reports),
    // in seat order; the driver [-1] is never included. Without config that
    // is the default layout's gunner [0] and commander [0,0].
    //   allTurrets vehicle         : all turrets except FFV seats that are
    //                                plain "turret" seats (offroad back seats)
    //   allTurrets [vehicle, true] : every turret, FFV included
    //   allTurrets [vehicle, false]: turrets that are not person turrets
    value allturrets_impl(runtime& rt, const std::shared_ptr<object>& veh, std::optional<bool> include_ffv)
    {
        std::vector<value> out;
        if (!veh || !veh->is_vehicle()) { return out; }
        for (auto& s : seats_of(rt, *veh))
        {
            if (s.turret.empty()) { continue; }
            if (include_ffv.has_value())
            {
                if (!*include_ffv && s.person_turret) { continue; }
            }
            else if (s.person_turret && s.role == "turret") { continue; }
            out.push_back(path_value(s.turret));
        }
        return out;
    }
    value allturrets_object(runtime& rt, value::cref right) { return allturrets_impl(rt, obj_of(right), std::nullopt); }
    value allturrets_array(runtime& rt, value::cref right)
    {
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 2>{ t_object(), t_boolean() })) { return std::vector<value>{}; }
        return allturrets_impl(rt, obj_of(arr->at(0)), bool_of(arr->at(1)));
    }
    value emptypositions_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto veh = obj_of(left);
        if (!veh || !veh->is_vehicle()) { return 0.0f; }
        auto want = to_lower(str_of(right));
        float n = 0;
        for (auto& s : seats_of(rt, *veh))
        {
            if (!s.unit.expired()) { continue; }
            if (want == "cargo" && s.role == "cargo") { n++; }
            else if (want == "driver" && s.role == "driver") { n++; }
            else if (want == "gunner" && s.role == "gunner") { n++; }
            else if (want == "commander" && s.role == "commander") { n++; }
        }
        return n;
    }

    // --------------------------------------------------------------- locks
    value lock_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto veh = obj_of(left);
        if (!veh) { warn_null(rt); return {}; }
        auto n = (int)num_of(right);
        state(rt, *veh).lock = n < 0 ? 0 : n > 3 ? 3 : n;
        return {};
    }
    value lock_object_boolean(runtime& rt, value::cref left, value::cref right)
    {
        auto veh = obj_of(left);
        if (!veh) { warn_null(rt); return {}; }
        state(rt, *veh).lock = bool_of(right) ? 2 : 0;
        return {};
    }
    value setvehiclelock_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto veh = obj_of(left);
        if (!veh) { warn_null(rt); return {}; }
        auto mode = to_upper(str_of(right));
        int n = mode == "UNLOCKED" ? 0 : mode == "DEFAULT" ? 1 : mode == "LOCKED" ? 2 : mode == "LOCKEDPLAYER" ? 3 : -1;
        if (n < 0) { warn(rt, "setVehicleLock", "Unknown lock state '" + str_of(right) + "', ignored."); return {}; }
        state(rt, *veh).lock = n;
        return {};
    }
    value locked_object(runtime& rt, value::cref right)
    {
        auto veh = obj_of(right);
        if (!veh) { return -1.0f; }
        return (float)state(rt, *veh).lock;
    }
    value lockcargo_object_boolean(runtime& rt, value::cref left, value::cref right)
    {
        auto veh = obj_of(left);
        if (!veh) { warn_null(rt); return {}; }
        for (auto& s : seats_of(rt, *veh)) { if (s.role == "cargo") { s.locked = bool_of(right); } }
        return {};
    }
    value lockcargo_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto veh = obj_of(left);
        if (!veh) { warn_null(rt); return {}; }
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 2>{ t_scalar(), t_boolean() })) { return {}; }
        if (auto s = find_seat(rt, *veh, "cargo", (int)num_of(arr->at(0)))) { s->locked = bool_of(arr->at(1)); }
        return {};
    }
    value lockedcargo_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto veh = obj_of(left);
        if (!veh) { return false; }
        auto s = find_seat(rt, *veh, "cargo", (int)num_of(right));
        return s ? s->locked : false;
    }
    value lockdriver_object_boolean(runtime& rt, value::cref left, value::cref right)
    {
        auto veh = obj_of(left);
        if (!veh) { warn_null(rt); return {}; }
        if (auto s = find_seat(rt, *veh, "driver")) { s->locked = bool_of(right); }
        return {};
    }
    value lockeddriver_object(runtime& rt, value::cref right)
    {
        auto veh = obj_of(right);
        if (!veh) { return false; }
        auto s = find_seat(rt, *veh, "driver");
        return s ? s->locked : false;
    }
    value lockturret_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto veh = obj_of(left);
        if (!veh) { warn_null(rt); return {}; }
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 2>{ t_array(), t_boolean() })) { return {}; }
        auto path = path_of(arr->at(0));
        if (auto s = path ? find_turret_seat(rt, *veh, *path) : nullptr) { s->locked = bool_of(arr->at(1)); }
        return {};
    }
    value lockedturret_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto veh = obj_of(left);
        if (!veh) { return false; }
        auto path = path_of(right);
        auto s = path ? find_turret_seat(rt, *veh, *path) : nullptr;
        return s ? s->locked : false;
    }

    // ------------------------------------------------- engine/fuel/cargo
    value engineon_object_boolean(runtime& rt, value::cref left, value::cref right)
    {
        auto veh = obj_of(left);
        if (!veh) { warn_null(rt); return {}; }
        auto& st = state(rt, *veh);
        // An engine without fuel, or of a wreck, does not start.
        st.engine_on = bool_of(right) && veh->is_vehicle() && veh->alive() && st.fuel > 0;
        return {};
    }
    value isengineon_object(runtime& rt, value::cref right)
    {
        auto veh = obj_of(right);
        if (!veh) { return false; }
        auto& st = state(rt, *veh);
        return st.engine_on && veh->alive() && st.fuel > 0;
    }
    value setfuel_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto veh = obj_of(left);
        if (!veh) { warn_null(rt); return {}; }
        auto& st = state(rt, *veh);
        st.fuel = clamp01(num_of(right));
        if (st.fuel <= 0) { st.engine_on = false; }
        return {};
    }
    value fuel_object(runtime& rt, value::cref right)
    {
        auto veh = obj_of(right);
        if (!veh || !veh->is_vehicle()) { return 0.0f; }
        return state(rt, *veh).fuel;
    }
    template<int Kind> // 0 fuel, 1 ammo, 2 repair
    value setcargores_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto veh = obj_of(left);
        if (!veh) { warn_null(rt); return {}; }
        auto& st = state(rt, *veh);
        auto v = clamp01(num_of(right));
        (Kind == 0 ? st.fuel_cargo : Kind == 1 ? st.ammo_cargo : st.repair_cargo) = v;
        return {};
    }
    template<int Kind>
    value getcargores_object(runtime& rt, value::cref right)
    {
        auto veh = obj_of(right);
        if (!veh) { return -1.0f; }
        auto& st = state(rt, *veh);
        return Kind == 0 ? st.fuel_cargo : Kind == 1 ? st.ammo_cargo : st.repair_cargo;
    }
}

namespace
{
    // ============================================================ hitpoints
    //
    // Hitpoints come from the object's CfgVehicles HitPoints class when its
    // config is known; otherwise from a fixed default set (Arma's infantry
    // hitpoints for units, hull/engine/fuel/body for vehicles). They follow
    // the overall damage: every setDamage sets every hitpoint to the new
    // value (units::on_damage_set), even when the overall damage does not
    // change, so setDamage 0 is a full repair. Destroying a fatal hitpoint
    // (HitHead/HitBody of a unit, HitHull of a vehicle) kills/destroys the
    // object, like in Arma.

    std::vector<hitpoint> default_hitpoints(runtime& rt, const object& obj)
    {
        std::vector<hitpoint> out;
        auto nav = obj.config().navigate(rt.confighost());
        if (!nav.empty() && nav.is_config_class())
        {
            auto hp = nav / "HitPoints";
            if (!hp.empty() && hp.is_config_class())
            {
                auto c = hp.to_container_ptr();
                for (size_t i = 0; i < c->size(); i++)
                {
                    auto child = hp.at(i);
                    if (child.empty() || !child.is_config_class()) { continue; }
                    hitpoint h;
                    h.name = std::string(child->name);
                    auto sel = child / "name";
                    h.selection = sel.empty() ? to_lower(h.name) : str_of(sel->value);
                    out.push_back(h);
                }
                if (!out.empty()) { return out; }
            }
        }
        if (obj.is_vehicle())
        {
            const std::array<std::pair<const char*, const char*>, 4> v = { { { "HitHull", "hull" }, { "HitEngine", "engine" }, { "HitFuel", "fuel" }, { "HitBody", "body" } } };
            for (auto& p : v) { out.push_back({ p.first, p.second, 0 }); }
        }
        else
        {
            const std::array<std::pair<const char*, const char*>, 12> u = { {
                { "HitFace", "face_hub" }, { "HitNeck", "neck" }, { "HitHead", "head" }, { "HitPelvis", "pelvis" },
                { "HitAbdomen", "spine1" }, { "HitDiaphragm", "spine2" }, { "HitChest", "spine3" }, { "HitBody", "body" },
                { "HitArms", "arms" }, { "HitHands", "hands" }, { "HitLegs", "legs" }, { "Incapacitated", "body" } } };
            for (auto& p : u) { out.push_back({ p.first, p.second, 0 }); }
        }
        return out;
    }

    std::vector<hitpoint>& hitpoints_of(runtime& rt, const object& obj)
    {
        auto& st = state(rt, obj);
        if (!st.hitpoints_initialized)
        {
            // Built on first use: until then only setDamage can have
            // damaged the object, and it sets every hitpoint.
            st.hitpoints_initialized = true;
            st.hitpoints = default_hitpoints(rt, obj);
            for (auto& h : st.hitpoints) { h.damage = obj.damage(); }
        }
        return st.hitpoints;
    }

    void set_hit(runtime& rt, object& obj, hitpoint& h, float dmg)
    {
        h.damage = clamp01(dmg);
        bool fatal = obj.is_vehicle() ? iequals(h.name, "HitHull") : (iequals(h.name, "HitHead") || iequals(h.name, "HitBody"));
        if (fatal && h.damage >= 1)
        {
            // Killed by the hit: the other hitpoints keep their damage.
            obj.damage(1);
        }
    }

    value getallhitpointsdamage_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return std::vector<value>{}; }
        std::vector<value> names, selections, damages;
        for (auto& h : hitpoints_of(rt, *obj))
        {
            names.push_back(h.name);
            selections.push_back(h.selection);
            damages.push_back(h.damage);
        }
        return std::vector<value>{ names, selections, damages };
    }
    hitpoint* find_hitpoint(runtime& rt, const object& obj, const std::string& name, bool by_selection)
    {
        for (auto& h : hitpoints_of(rt, obj)) { if (iequals(by_selection ? h.selection : h.name, name)) { return &h; } }
        return nullptr;
    }
    value gethitpointdamage_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return 0.0f; }
        auto h = find_hitpoint(rt, *obj, str_of(right), false);
        return h ? h->damage : 0.0f;
    }
    value gethit_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return {}; }
        auto h = find_hitpoint(rt, *obj, str_of(right), true);
        if (!h) { return {}; }
        return h->damage;
    }
    value gethitindex_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return 0.0f; }
        auto& hps = hitpoints_of(rt, *obj);
        auto i = (int)num_of(right, -1);
        if (i < 0 || (size_t)i >= hps.size()) { return 0.0f; }
        return hps[(size_t)i].damage;
    }
    value sethitpointdamage_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto arr = right.data<d_array>();
        if (arr->size() < 2 || !arr->at(0).is<t_string>() || !arr->at(1).is<t_scalar>())
        {
            rt.__logmsg(err::ExpectedMinimumArraySizeMissmatchWeak(diag(rt), 2, arr->size()));
            return {};
        }
        auto h = find_hitpoint(rt, *obj, str_of(arr->at(0)), false);
        if (!h) { warn(rt, "setHitPointDamage", "Unknown hitpoint '" + str_of(arr->at(0)) + "'."); return {}; }
        set_hit(rt, *obj, *h, num_of(arr->at(1)));
        return {};
    }
    value sethit_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto arr = right.data<d_array>();
        if (arr->size() < 2 || !arr->at(0).is<t_string>() || !arr->at(1).is<t_scalar>())
        {
            rt.__logmsg(err::ExpectedMinimumArraySizeMissmatchWeak(diag(rt), 2, arr->size()));
            return {};
        }
        auto h = find_hitpoint(rt, *obj, str_of(arr->at(0)), true);
        if (!h) { warn(rt, "setHit", "Unknown selection '" + str_of(arr->at(0)) + "'."); return {}; }
        set_hit(rt, *obj, *h, num_of(arr->at(1)));
        return {};
    }
    value sethitindex_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto arr = right.data<d_array>();
        if (arr->size() < 2 || !arr->at(0).is<t_scalar>() || !arr->at(1).is<t_scalar>())
        {
            rt.__logmsg(err::ExpectedMinimumArraySizeMissmatchWeak(diag(rt), 2, arr->size()));
            return {};
        }
        auto& hps = hitpoints_of(rt, *obj);
        auto i = (int)num_of(arr->at(0), -1);
        if (i < 0 || (size_t)i >= hps.size()) { warn(rt, "setHitIndex", "Hit index out of range."); return {}; }
        set_hit(rt, *obj, hps[(size_t)i], num_of(arr->at(1)));
        return {};
    }
    value setdamage_object_array(runtime& rt, value::cref left, value::cref right)
    {
        // [damage, useEffects, killer, instigator] - effects and kill credit
        // have nothing to act on here, the damage itself is applied.
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto arr = right.data<d_array>();
        if (arr->size() < 1 || !arr->at(0).is<t_scalar>())
        {
            rt.__logmsg(err::ExpectedArrayTypeMissmatchWeak(diag(rt), 0, t_scalar(), arr->size() < 1 ? type(t_nothing()) : arr->at(0).type()));
            return {};
        }
        obj->damage(num_of(arr->at(0)));
        sqf::operators::units::on_damage_set(rt, *obj);
        return {};
    }
    value canmove_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj || !obj->alive()) { return false; }
        if (obj->is_vehicle())
        {
            auto h = find_hitpoint(rt, *obj, "HitEngine", false);
            return !(h && h->damage >= 0.9f);
        }
        auto legs = find_hitpoint(rt, *obj, "HitLegs", false);
        return !(legs && legs->damage >= 1);
    }

    // ------------------------------------------------------ animation sources
    std::vector<std::pair<std::string, float>>::iterator find_phase(object_state& st, const std::string& name)
    {
        auto lname = to_lower(name);
        return std::find_if(st.animation_phases.begin(), st.animation_phases.end(), [&](const auto& p) { return p.first == lname; });
    }
    void set_phase(runtime& rt, const object& obj, const std::string& name, float phase)
    {
        auto& st = state(rt, obj);
        auto it = find_phase(st, name);
        // No animation runs: the target phase is reached at once.
        if (it != st.animation_phases.end()) { it->second = phase; }
        else { st.animation_phases.push_back({ to_lower(name), phase }); }
    }
    value animate_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto arr = right.data<d_array>();
        if (arr->size() < 2 || !arr->at(0).is<t_string>() || !arr->at(1).is<t_scalar>())
        {
            rt.__logmsg(err::ExpectedMinimumArraySizeMissmatchWeak(diag(rt), 2, arr->size()));
            return {};
        }
        set_phase(rt, *obj, str_of(arr->at(0)), num_of(arr->at(1)));
        return {};
    }
    value animatedoor_object_array(runtime& rt, value::cref left, value::cref right) { return animate_object_array(rt, left, right); }
    value animationphase_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return 0.0f; }
        auto& st = state(rt, *obj);
        auto it = find_phase(st, str_of(right));
        return it == st.animation_phases.end() ? 0.0f : it->second;
    }

    // ---------------------------------------------- visibility / simulation
    value hideobject_object_boolean(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).hidden = bool_of(right);
        return {};
    }
    value isobjecthidden_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        return obj ? state(rt, *obj).hidden : false;
    }
    value enablesimulation_object_boolean(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).simulation = bool_of(right);
        return {};
    }
    value simulationenabled_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        return obj ? state(rt, *obj).simulation : false;
    }
    value enabledynamicsimulation_any_boolean(runtime& rt, value::cref left, value::cref right)
    {
        if (auto grp = grp_of(left)) { state(rt, *grp).dynamic_simulation = bool_of(right); return {}; }
        if (auto obj = obj_of(left)) { state(rt, *obj).dynamic_simulation = bool_of(right); return {}; }
        warn_null(rt);
        return {};
    }
    value dynamicsimulationenabled_any(runtime& rt, value::cref right)
    {
        if (auto grp = grp_of(right)) { return state(rt, *grp).dynamic_simulation; }
        if (auto obj = obj_of(right)) { return state(rt, *obj).dynamic_simulation; }
        return false;
    }
    value triggerdynamicsimulation_object_boolean(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).trigger_dynamic_simulation = bool_of(right);
        return {};
    }
    value cantriggerdynamicsimulation_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return false; }
        auto& st = state(rt, *obj);
        if (st.trigger_dynamic_simulation.has_value()) { return *st.trigger_dynamic_simulation; }
        // Players wake up dynamically simulated entities by default.
        return obj == rt.storage<object::object_storage>().player();
    }
    value setdynamicsimulationdistance_string_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto category = to_upper(str_of(left));
        auto& list = session(rt).dynamic_simulation_distances;
        auto it = std::find_if(list.begin(), list.end(), [&](const auto& p) { return p.first == category; });
        if (it == list.end()) { warn(rt, "setDynamicSimulationDistance", "Unknown category '" + str_of(left) + "', ignored."); return {}; }
        it->second = num_of(right);
        return {};
    }
    value dynamicsimulationdistance_string(runtime& rt, value::cref right)
    {
        auto category = to_upper(str_of(right));
        auto& list = session(rt).dynamic_simulation_distances;
        auto it = std::find_if(list.begin(), list.end(), [&](const auto& p) { return p.first == category; });
        return it == list.end() ? 0.0f : it->second;
    }
    value setdynamicsimulationdistancecoef_string_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto cls = to_upper(str_of(left));
        auto& list = session(rt).dynamic_simulation_coefs;
        auto it = std::find_if(list.begin(), list.end(), [&](const auto& p) { return p.first == cls; });
        if (it == list.end()) { list.emplace_back(cls, num_of(right)); }
        else { it->second = num_of(right); }
        return {};
    }
    value dynamicsimulationdistancecoef_string(runtime& rt, value::cref right)
    {
        auto cls = to_upper(str_of(right));
        auto& list = session(rt).dynamic_simulation_coefs;
        auto it = std::find_if(list.begin(), list.end(), [&](const auto& p) { return p.first == cls; });
        return it == list.end() ? 1.0f : it->second;
    }
    value enabledynamicsimulationsystem_boolean(runtime& rt, value::cref right)
    {
        session(rt).dynamic_simulation_system = bool_of(right);
        return {};
    }
    value dynamicsimulationsystemenabled_(runtime& rt) { return session(rt).dynamic_simulation_system; }

    // ------------------------------------------------------------ textures
    value setobjecttexture_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 2>{ t_scalar(), t_string() })) { return {}; }
        auto i = (int)num_of(arr->at(0), -1);
        if (i < 0 || i > 63) { warn(rt, "setObjectTexture", "Texture index out of range."); return {}; }
        auto& tex = state(rt, *obj).textures;
        if (tex.size() <= (size_t)i) { tex.resize((size_t)i + 1); }
        tex[(size_t)i] = str_of(arr->at(1));
        return {};
    }
    value getobjecttextures_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        std::vector<value> out;
        if (!obj) { return out; }
        for (auto& t : state(rt, *obj).textures) { out.push_back(t); }
        return out;
    }

    // ---------------------------------------------------------------- mass
    value getmass_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return 0.0f; }
        auto& st = state(rt, *obj);
        if (st.mass.has_value()) { return *st.mass; }
        // No PhysX geometry is loaded: a fixed default per kind of object.
        return obj->is_vehicle() ? 1000.0f : 80.0f;
    }
    value setmass_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto m = num_of(right);
        state(rt, *obj).mass = m < 0 ? 0.0f : m;
        return {};
    }
    value setmass_object_array(runtime& rt, value::cref left, value::cref right)
    {
        // [mass, transitionTime] - the transition is instant here.
        auto arr = right.data<d_array>();
        if (arr->size() < 1 || !arr->at(0).is<t_scalar>()) { rt.__logmsg(err::ExpectedMinimumArraySizeMissmatchWeak(diag(rt), 1, arr->size())); return {}; }
        return setmass_object_scalar(rt, left, arr->at(0));
    }
    value getmodelinfo_object(runtime& rt, value::cref right)
    {
        // [modelName, modelPath, hasSkeleton, boundingCenter] - no models are loaded.
        auto obj = obj_of(right);
        if (!obj) { return std::vector<value>{}; }
        return std::vector<value>{ ""s, ""s, !obj->is_vehicle(), vec3_value({}) };
    }

    // ------------------------------------------------------- simple objects
    value createsimpleobject_array(runtime& rt, value::cref right)
    {
        // [shapeOrClass, positionASL, local] - no model/terrain: the position is stored as given.
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 3>{ t_string(), t_array(), t_boolean() }, 2)) { return obj_value({}); }
        auto pos = position_of(rt, arr->at(1));
        if (!pos) { rt.__logmsg(err::ExpectedArrayTypeMissmatchWeak(diag(rt), 1, t_array(), arr->at(1).type())); return obj_value({}); }
        config conf;
        auto cfg = rt.confighost().root() / "CfgVehicles";
        if (!cfg.empty())
        {
            auto entry = cfg / str_of(arr->at(0));
            if (!entry.empty()) { conf = *entry; }
        }
        auto obj = object::create(rt, conf, true, str_of(arr->at(0)));
        obj->position(*pos);
        auto& st = state(rt, *obj);
        st.simple_object = true;
        st.simulation = false;
        return obj_value(obj);
    }
    value issimpleobject_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        return obj ? state(rt, *obj).simple_object : false;
    }

    // ------------------------------------------------------------- actions
    value actionids_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return std::vector<value>{}; }
        std::vector<value> out;
        for (auto& a : obj->actions()) { out.emplace_back(static_cast<float>(a.first)); }
        return out;
    }
    // actionParams: [title, script, arguments, priority, showWindow,
    // hideOnUse, shortcut, condition, radius, unconscious,
    // textWindowBackground, textWindowForeground, selection, memoryPoint].
    // addAction stores its argument array as given, so missing optional
    // entries take addAction's defaults here.
    value default_action_params()
    {
        return std::vector<value>{ ""s, ""s, value(), 1.5f, true, true, ""s, ""s, 50.0f, false, ""s, ""s, ""s, ""s };
    }
    std::string script_text(value::cref v)
    {
        if (auto code = v.data_try<d_code>())
        {
            // The expression without the braces the code prints with.
            auto text = code->to_string_sqf();
            if (text.size() >= 2 && text.front() == '{' && text.back() == '}')
            {
                text = text.substr(1, text.size() - 2);
                auto first = text.find_first_not_of(' ');
                auto last = text.find_last_not_of(' ');
                text = first == std::string::npos ? std::string() : text.substr(first, last - first + 1);
            }
            return text;
        }
        return str_of(v);
    }
    const value* find_action(const object& obj, size_t id)
    {
        for (auto& a : obj.actions()) { if (a.first == id) { return &a.second; } }
        return nullptr;
    }
    value actionparams_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return default_action_params(); }
        auto id = num_of(right, -1);
        if (id < 0) { return default_action_params(); }
        auto* action = find_action(*obj, (size_t)id);
        if (!action) { return default_action_params(); }
        auto args = action->data_try<d_array>();
        if (!args) { return default_action_params(); }
        auto at = [&](size_t i, value def) -> value { return i < args->size() && !args->at(i).empty() ? args->at(i) : def; };
        std::array<value, 2> texts = { ""s, ""s };
        for (auto& t : state(rt, *obj).action_window_texts) { if (t.first == (size_t)id) { texts = t.second; } }
        return std::vector<value>{
            at(0, ""s),
            script_text(at(1, ""s)),
            args->size() > 2 ? args->at(2) : value(),
            at(3, 1.5f),
            at(4, true),
            at(5, true),
            at(6, ""s),
            at(7, "true"s),
            at(8, 50.0f),
            at(9, false),
            texts[0],
            texts[1],
            at(10, ""s),
            at(11, ""s)
        };
    }
    value setuseractiontext_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto arr = right.data<d_array>();
        if (arr->size() < 2 || arr->size() > 4)
        {
            rt.__logmsg(err::ExpectedArraySizeMissmatch(diag(rt), 2, 4, arr->size()));
            return {};
        }
        if (!arr->at(0).is<t_scalar>())
        {
            rt.__logmsg(err::ExpectedArrayTypeMissmatch(diag(rt), 0, t_scalar(), arr->at(0).type()));
            return {};
        }
        for (size_t i = 1; i < arr->size(); ++i)
        {
            if (!arr->at(i).is<t_string>() && !arr->at(i).is<t_text>())
            {
                rt.__logmsg(err::ExpectedArrayTypeMissmatch(diag(rt), i, std::array<type, 2>{ t_string(), t_text() }, arr->at(i).type()));
                return {};
            }
        }
        auto id = num_of(arr->at(0), -1);
        if (id < 0) { return {}; }
        auto* action = find_action(*obj, (size_t)id);
        if (!action) { return {}; }
        // A new array: the stored one is the very array the script passed to
        // addAction, which must not change under it.
        auto old_args = action->data_try<d_array>();
        auto args = old_args ? std::make_shared<d_array>(old_args->value()) : std::make_shared<d_array>();
        if (args->empty()) { args->push_back(arr->at(1)); }
        else { (*args)[0] = arr->at(1); }
        obj->set_action((size_t)id, value(args));
        std::array<value, 2> texts = { arr->size() > 2 ? arr->at(2) : value(""s), arr->size() > 3 ? arr->at(3) : value(""s) };
        auto& list = state(rt, *obj).action_window_texts;
        auto it = std::find_if(list.begin(), list.end(), [&](const auto& t) { return t.first == (size_t)id; });
        if (it == list.end()) { list.emplace_back((size_t)id, texts); }
        else { it->second = texts; }
        return {};
    }
    value removeallactions_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { warn_null(rt); return {}; }
        std::vector<size_t> ids;
        for (auto& a : obj->actions()) { ids.push_back(a.first); }
        for (auto id : ids) { obj->remove_action(id); }
        return {};
    }

    // ----------------------------------------------------------- ownership
    value setowner_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return false; }
        auto id = num_of(right);
        // Only the server may transfer ownership, and only to a real machine id.
        if (id < 2) { return false; }
        state(rt, *obj).owner = id;
        return true;
    }
    value setgroupowner_group_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto grp = grp_of(left);
        if (!grp) { return false; }
        auto id = num_of(right);
        if (id < 2) { return false; }
        state(rt, *grp).owner = id;
        // Arma moves the group's units along with it.
        for (auto& it : *grp) { if (!it->is_null()) { state(rt, *it->value()).owner = id; } }
        return true;
    }
    value groupowner_group(runtime& rt, value::cref right)
    {
        auto grp = grp_of(right);
        if (!grp) { return 0.0f; }
        return state(rt, *grp).owner;
    }

    // --------------------------------------------------------- score/rating
    value addscore_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).score += num_of(right);
        return {};
    }
    value addrating_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).rating += num_of(right);
        return {};
    }
    value score_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        return obj ? state(rt, *obj).score : 0.0f;
    }
    value rating_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        return obj ? state(rt, *obj).rating : 0.0f;
    }

    // ------------------------------------------------------------- fatigue
    value enablefatigue_object_boolean(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto& st = state(rt, *obj);
        st.fatigue_enabled = bool_of(right);
        if (!st.fatigue_enabled) { st.fatigue = 0; }
        return {};
    }
    value setfatigue_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        auto& st = state(rt, *obj);
        if (st.fatigue_enabled) { st.fatigue = clamp01(num_of(right)); }
        return {};
    }
    value getfatigue_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        return obj ? state(rt, *obj).fatigue : 0.0f;
    }

    // ---------------------------------------------------------------- chat
    // No radio and no chat window: the message goes to the log.
    template<int Kind> // 0 group, 1 side, 2 vehicle, 3 global, 4 command
    value chat_any_string(runtime& rt, value::cref left, value::cref right)
    {
        static const char* channels[] = { "GROUP-CHAT", "SIDE-CHAT", "VEHICLE-CHAT", "GLOBAL-CHAT", "COMMAND-CHAT" };
        std::string from;
        if (auto obj = obj_of(left)) { from = value(name_object(rt, left)).data<d_string, std::string>() + ": "; }
        rt.__logmsg(err::InfoMessage(diag(rt), channels[Kind], from + str_of(right)));
        return {};
    }

    // ---------------------------------------------------------- no-op object state
    value enableweapondisassembly_object_boolean(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).weapon_disassembly = bool_of(right);
        return {};
    }
    value setautonomous_object_boolean(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).autonomous = bool_of(right);
        return {};
    }
    value isautonomous_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        return obj ? state(rt, *obj).autonomous : false;
    }
    value setconvoyseparation_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).convoy_separation = num_of(right);
        return {};
    }
    value setlightbrightness_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).light_brightness = num_of(right);
        return {};
    }
    value speaker_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        return obj ? state(rt, *obj).speaker : ""s;
    }
    value setspeaker_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).speaker = str_of(right);
        return {};
    }
    // No identities (CfgIdentities/CfgFaces) are applied to units here, so
    // every man starts with the same stock Arma 3 face class until setFace
    // changes it. Anything that is not a man has no face.
    const std::string default_face = "WhiteHead_01";
    bool has_face(runtime& rt, const object& o) { return sqf::operators::world::is_kind_of(rt, o, "CAManBase"); }
    value face_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj || !has_face(rt, *obj)) { return ""s; }
        auto& st = state(rt, *obj);
        return st.face.has_value() ? *st.face : default_face;
    }
    value setface_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        if (!has_face(rt, *obj)) { return {}; }
        state(rt, *obj).face = str_of(right);
        return {};
    }
    value synchronizedobjects_object(runtime& rt, value::cref right)
    {
        // No editor placement exists, so nothing is synchronized.
        return std::vector<value>{};
    }

    // --------------------------------------------------------------- curator
    value addcuratoreditableobjects_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto curator = obj_of(left);
        if (!curator) { warn_null(rt); return {}; }
        auto arr = right.data<d_array>();
        if (arr->size() < 1 || !arr->at(0).is<t_array>()) { rt.__logmsg(err::ExpectedArrayTypeMissmatchWeak(diag(rt), 0, t_array(), arr->size() < 1 ? type(t_nothing()) : arr->at(0).type())); return {}; }
        auto& list = state(rt, *curator).curator_editable;
        prune_expired(list);
        for (auto& o : objects_of(arr->at(0)))
        {
            if (std::find_if(list.begin(), list.end(), [&](const auto& w) { return w.lock() == o; }) == list.end()) { list.push_back(o); }
        }
        return {};
    }
    value removecuratoreditableobjects_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto curator = obj_of(left);
        if (!curator) { warn_null(rt); return {}; }
        auto arr = right.data<d_array>();
        if (arr->size() < 1) { return {}; }
        auto& list = state(rt, *curator).curator_editable;
        for (auto& o : objects_of(arr->at(0)))
        {
            list.erase(std::remove_if(list.begin(), list.end(), [&](const auto& w) { auto l = w.lock(); return !l || l == o; }), list.end());
        }
        return {};
    }
    value curatoreditableobjects_object(runtime& rt, value::cref right)
    {
        std::vector<value> out;
        auto curator = obj_of(right);
        if (!curator) { return out; }
        for (auto& w : state(rt, *curator).curator_editable) { if (auto o = w.lock()) { out.push_back(obj_value(o)); } }
        return out;
    }
    value curatorselected_()
    {
        // [objects, groups, waypoints, markers] - there is no Zeus interface to select with.
        return std::vector<value>{ std::vector<value>{}, std::vector<value>{}, std::vector<value>{}, std::vector<value>{} };
    }
    value curatorselected_rt(runtime& rt) { return curatorselected_(); }
    value allcurators_(runtime& rt)
    {
        // Curator logic modules are editor-only; none can exist here.
        return std::vector<value>{};
    }
    value addtoremainscollector_array(runtime& rt, value::cref right)
    {
        // Stored only: the garbage collector never runs in this VM.
        auto& list = session(rt).remains_collector;
        prune_expired(list);
        for (auto& o : objects_of(right)) { list.push_back(o); }
        return {};
    }
    value addresources_object_array(runtime& rt, value::cref left, value::cref right)
    {
        // Team-member resources: there are no team members to hold them.
        return {};
    }
}

namespace
{
    // ============================================================= triggers
    //
    // A trigger is an object (so position/setPos/deleteVehicle/getVariable
    // work on it) with its area, activation and statements stored. Nothing
    // evaluates triggers in this VM: they never activate and list is empty.

    std::shared_ptr<object> trigger_of(runtime& rt, value::cref v)
    {
        auto obj = obj_of(v);
        if (!obj) { warn_null(rt); return {}; }
        auto& st = state(rt, *obj);
        if (!st.trigger.is_trigger) { warn(rt, "trigger", "Object is not a trigger."); return {}; }
        return obj;
    }
    value createtrigger_array(runtime& rt, value::cref right)
    {
        auto arr = right.data<d_array>();
        // [type, position (array or object), makeGlobal]; check_type has no "any" slot.
        if (arr->size() < 2) { rt.__logmsg(err::ExpectedMinimumArraySizeMissmatchWeak(diag(rt), 2, arr->size())); return obj_value({}); }
        if (!arr->at(0).is<t_string>()) { rt.__logmsg(err::ExpectedArrayTypeMissmatchWeak(diag(rt), 0, t_string(), arr->at(0).type())); return obj_value({}); }
        auto pos = position_of(rt, arr->at(1));
        if (!pos) { rt.__logmsg(err::ExpectedArrayTypeMissmatchWeak(diag(rt), 1, t_array(), arr->at(1).type())); return obj_value({}); }
        config conf;
        auto cfg = rt.confighost().root() / "CfgVehicles";
        if (!cfg.empty())
        {
            auto entry = cfg / str_of(arr->at(0));
            if (!entry.empty()) { conf = *entry; }
        }
        auto obj = object::create(rt, conf, true, str_of(arr->at(0)));
        obj->position(*pos);
        state(rt, *obj).trigger.is_trigger = true;
        return obj_value(obj);
    }
    value settriggerarea_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto trg = trigger_of(rt, left);
        if (!trg) { return {}; }
        auto arr = right.data<d_array>();
        // [a, b, angle, isRectangle, c]
        if (!arr->check_type(rt, std::array<type, 5>{ t_scalar(), t_scalar(), t_scalar(), t_boolean(), t_scalar() }, 4)) { return {}; }
        auto& t = state(rt, *trg).trigger;
        t.a = num_of(arr->at(0));
        t.b = num_of(arr->at(1));
        t.angle = num_of(arr->at(2));
        t.rectangle = bool_of(arr->at(3));
        t.c = arr->size() > 4 ? num_of(arr->at(4), -1) : -1;
        return {};
    }
    value triggerarea_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj || !state(rt, *obj).trigger.is_trigger) { return std::vector<value>{}; }
        auto& t = state(rt, *obj).trigger;
        return std::vector<value>{ t.a, t.b, t.angle, t.rectangle, t.c };
    }
    value settriggeractivation_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto trg = trigger_of(rt, left);
        if (!trg) { return {}; }
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 3>{ t_string(), t_string(), t_boolean() })) { return {}; }
        auto& t = state(rt, *trg).trigger;
        t.activation_by = to_upper(str_of(arr->at(0)));
        t.activation_type = to_upper(str_of(arr->at(1)));
        t.repeating = bool_of(arr->at(2));
        return {};
    }
    value triggeractivation_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj || !state(rt, *obj).trigger.is_trigger) { return std::vector<value>{}; }
        auto& t = state(rt, *obj).trigger;
        return std::vector<value>{ t.activation_by, t.activation_type, t.repeating };
    }
    value settriggerstatements_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto trg = trigger_of(rt, left);
        if (!trg) { return {}; }
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 3>{ t_string(), t_string(), t_string() })) { return {}; }
        auto& t = state(rt, *trg).trigger;
        t.condition = str_of(arr->at(0));
        t.on_activation = str_of(arr->at(1));
        t.on_deactivation = str_of(arr->at(2));
        return {};
    }
    value triggerstatements_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj || !state(rt, *obj).trigger.is_trigger) { return std::vector<value>{}; }
        auto& t = state(rt, *obj).trigger;
        return std::vector<value>{ t.condition, t.on_activation, t.on_deactivation };
    }
    value settriggerinterval_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto trg = trigger_of(rt, left);
        if (!trg) { return {}; }
        state(rt, *trg).trigger.interval = num_of(right, 0.5f);
        return {};
    }
    value triggerinterval_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj || !state(rt, *obj).trigger.is_trigger) { return -1.0f; }
        return state(rt, *obj).trigger.interval;
    }
    value settriggertext_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto trg = trigger_of(rt, left);
        if (!trg) { return {}; }
        state(rt, *trg).trigger.text = str_of(right);
        return {};
    }
    value triggertext_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj || !state(rt, *obj).trigger.is_trigger) { return ""s; }
        return state(rt, *obj).trigger.text;
    }
    value settriggertype_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto trg = trigger_of(rt, left);
        if (!trg) { return {}; }
        state(rt, *trg).trigger.type = to_upper(str_of(right));
        return {};
    }
    value triggertype_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj || !state(rt, *obj).trigger.is_trigger) { return ""s; }
        return state(rt, *obj).trigger.type;
    }
    value settriggertimeout_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto trg = trigger_of(rt, left);
        if (!trg) { return {}; }
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 4>{ t_scalar(), t_scalar(), t_scalar(), t_boolean() })) { return {}; }
        auto& t = state(rt, *trg).trigger;
        t.timeout = { num_of(arr->at(0)), num_of(arr->at(1)), num_of(arr->at(2)) };
        t.timeout_interruptible = bool_of(arr->at(3));
        return {};
    }
    value triggertimeout_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj || !state(rt, *obj).trigger.is_trigger) { return std::vector<value>{}; }
        auto& t = state(rt, *obj).trigger;
        return std::vector<value>{ t.timeout[0], t.timeout[1], t.timeout[2], t.timeout_interruptible };
    }
    value triggeractivated_object(runtime& rt, value::cref right) { return false; }
    value list_object(runtime& rt, value::cref right)
    {
        // Triggers are never evaluated, so no object is ever listed.
        return std::vector<value>{};
    }
    value setside_object_side(runtime& rt, value::cref left, value::cref right)
    {
        auto trg = trigger_of(rt, left);
        if (!trg) { return {}; }
        state(rt, *trg).trigger.side = right.data<d_side>()->value();
        return {};
    }

    // ============================================================ waypoints
    //
    // A waypoint is [group, index] exactly as in Arma: deleting one shifts
    // the indices of those behind it. Every group starts with waypoint 0 and
    // currentWaypoint 1. Nothing moves along waypoints - their data is stored
    // and read back.

    struct wp_ref { std::shared_ptr<group> grp; size_t index; };

    std::optional<wp_ref> wp_of(runtime& rt, value::cref v, bool quiet = false)
    {
        auto arr = v.data_try<d_array>();
        if (!arr || arr->size() < 2 || !arr->at(0).is<t_group>() || !arr->at(1).is<t_scalar>())
        {
            if (!quiet) { warn(rt, "waypoint", "Expected a waypoint [group, index]."); }
            return std::nullopt;
        }
        auto grp = grp_of(arr->at(0));
        if (!grp) { if (!quiet) { warn_null(rt); } return std::nullopt; }
        auto i = num_of(arr->at(1), -1);
        auto& gs = state(rt, *grp);
        if (i < 0 || (size_t)i >= gs.waypoints.size())
        {
            if (!quiet) { warn(rt, "waypoint", "Waypoint index out of range."); }
            return std::nullopt;
        }
        return wp_ref{ grp, (size_t)i };
    }
    waypoint& wp_data(runtime& rt, const wp_ref& r) { return state(rt, *r.grp).waypoints[r.index]; }
    value wp_value(const std::shared_ptr<group>& g, size_t index) { return std::vector<value>{ grp_value(g), (float)index }; }

    value addwaypoint_group_array(runtime& rt, value::cref left, value::cref right)
    {
        // [center, radius, index, name]
        auto grp = grp_of(left);
        if (!grp) { warn_null(rt); return std::vector<value>{ grp_value({}), -1.0f }; }
        auto arr = right.data<d_array>();
        if (arr->size() < 2) { rt.__logmsg(err::ExpectedMinimumArraySizeMissmatchWeak(diag(rt), 2, arr->size())); return wp_value(grp, 0); }
        auto pos = position_of(rt, arr->at(0));
        if (!pos) { rt.__logmsg(err::ExpectedArrayTypeMissmatchWeak(diag(rt), 0, t_array(), arr->at(0).type())); pos = vec3(); }
        waypoint wp;
        // No random placement: the waypoint sits exactly on its center, the
        // radius is only remembered.
        wp.position = *pos;
        wp.placement_radius = num_of(arr->at(1), 0);
        if (arr->size() > 3) { wp.name = str_of(arr->at(3)); }
        auto& gs = state(rt, *grp);
        auto index = arr->size() > 2 ? num_of(arr->at(2), -1) : -1.0f;
        size_t at = index < 0 || (size_t)index >= gs.waypoints.size() ? gs.waypoints.size() : (size_t)index;
        gs.waypoints.insert(gs.waypoints.begin() + (std::ptrdiff_t)at, wp);
        return wp_value(grp, at);
    }
    value deletewaypoint_array(runtime& rt, value::cref right)
    {
        auto r = wp_of(rt, right);
        if (!r) { return {}; }
        auto& gs = state(rt, *r->grp);
        gs.waypoints.erase(gs.waypoints.begin() + (std::ptrdiff_t)r->index);
        if (r->index < gs.current_waypoint && gs.current_waypoint > 0) { gs.current_waypoint--; }
        if (gs.current_waypoint > gs.waypoints.size()) { gs.current_waypoint = gs.waypoints.size(); }
        return {};
    }
    value waypoints_any(runtime& rt, value::cref right)
    {
        std::shared_ptr<group> grp = grp_of(right);
        if (!grp) { if (auto o = obj_of(right)) { grp = group_of(*o); } }
        std::vector<value> out;
        if (!grp) { return out; }
        auto& gs = state(rt, *grp);
        for (size_t i = 0; i < gs.waypoints.size(); i++) { out.push_back(wp_value(grp, i)); }
        return out;
    }
    value currentwaypoint_group(runtime& rt, value::cref right)
    {
        auto grp = grp_of(right);
        if (!grp) { return 0.0f; }
        return (float)state(rt, *grp).current_waypoint;
    }
    value setcurrentwaypoint_group_array(runtime& rt, value::cref left, value::cref right)
    {
        auto grp = grp_of(left);
        if (!grp) { warn_null(rt); return {}; }
        auto r = wp_of(rt, right);
        if (!r) { return {}; }
        // The waypoint may come from another group; only its index matters,
        // as in Arma.
        auto& gs = state(rt, *grp);
        gs.current_waypoint = std::min(r->index, gs.waypoints.size());
        return {};
    }
    value lockwp_any_boolean(runtime& rt, value::cref left, value::cref right)
    {
        // The Object form locks the waypoints of the unit's group.
        if (auto grp = order_target_group(rt, "lockWP", left)) { state(rt, *grp).lock_wp = bool_of(right); }
        return {};
    }

    value waypointposition_array(runtime& rt, value::cref right)
    {
        auto r = wp_of(rt, right, true);
        if (!r) { return vec3_value({}); }
        return vec3_value(wp_data(rt, *r).position);
    }
    value setwppos_array_array(runtime& rt, value::cref left, value::cref right)
    {
        auto r = wp_of(rt, left);
        if (!r) { return {}; }
        auto pos = position_of(rt, right);
        if (!pos) { rt.__logmsg(err::ExpectedArrayTypeMissmatchWeak(diag(rt), 0, t_array(), right.type())); return {}; }
        wp_data(rt, *r).position = *pos;
        return {};
    }
    value setwaypointposition_array_array(runtime& rt, value::cref left, value::cref right)
    {
        // [center, radius]
        auto r = wp_of(rt, left);
        if (!r) { return {}; }
        auto arr = right.data<d_array>();
        if (arr->size() < 1) { rt.__logmsg(err::ExpectedMinimumArraySizeMissmatchWeak(diag(rt), 2, arr->size())); return {}; }
        auto pos = position_of(rt, arr->at(0));
        if (!pos) { rt.__logmsg(err::ExpectedArrayTypeMissmatchWeak(diag(rt), 0, t_array(), arr->at(0).type())); return {}; }
        auto& wp = wp_data(rt, *r);
        wp.position = *pos;
        if (arr->size() > 1) { wp.placement_radius = num_of(arr->at(1), 0); }
        return {};
    }

    enum class wp_str { type, speed, behaviour, combat_mode, formation, name, description, script };
    std::string& wp_field(waypoint& wp, wp_str f)
    {
        switch (f)
        {
        case wp_str::type: return wp.type;
        case wp_str::speed: return wp.speed;
        case wp_str::behaviour: return wp.behaviour;
        case wp_str::combat_mode: return wp.combat_mode;
        case wp_str::formation: return wp.formation;
        case wp_str::name: return wp.name;
        case wp_str::description: return wp.description;
        default: return wp.script;
        }
    }
    bool wp_valid(runtime& rt, wp_str f, const std::string& v)
    {
        switch (f)
        {
        case wp_str::type: return valid_mode(rt, "setWaypointType", v, { "MOVE", "DESTROY", "GETIN", "SAD", "JOIN", "LEADER", "GETOUT", "CYCLE", "LOAD", "UNLOAD", "TR UNLOAD", "HOLD", "SENTRY", "GUARD", "TALK", "SCRIPTED", "SUPPORT", "GETIN NEAREST", "DISMISS", "LOITER", "LAND", "AND", "OR" });
        case wp_str::speed: return valid_mode(rt, "setWaypointSpeed", v, { "UNCHANGED", "LIMITED", "NORMAL", "FULL" });
        case wp_str::behaviour: return valid_mode(rt, "setWaypointBehaviour", v, { "UNCHANGED", "CARELESS", "SAFE", "AWARE", "COMBAT", "STEALTH" });
        case wp_str::combat_mode: return valid_mode(rt, "setWaypointCombatMode", v, { "NO CHANGE", "BLUE", "GREEN", "WHITE", "YELLOW", "RED" });
        case wp_str::formation: return valid_mode(rt, "setWaypointFormation", v, { "NO CHANGE", "COLUMN", "STAG COLUMN", "WEDGE", "ECH LEFT", "ECH RIGHT", "VEE", "LINE", "FILE", "DIAMOND" });
        default: return true;
        }
    }
    template<wp_str F>
    value setwp_str(runtime& rt, value::cref left, value::cref right)
    {
        auto r = wp_of(rt, left);
        if (!r) { return {}; }
        auto v = str_of(right);
        bool enumerated = F != wp_str::name && F != wp_str::description && F != wp_str::script;
        if (enumerated) { v = to_upper(v); if (!wp_valid(rt, F, v)) { return {}; } }
        wp_field(wp_data(rt, *r), F) = v;
        return {};
    }
    template<wp_str F>
    value getwp_str(runtime& rt, value::cref right)
    {
        auto r = wp_of(rt, right, true);
        if (!r) { return ""s; }
        return wp_field(wp_data(rt, *r), F);
    }
    value setwaypointscript_array_string(runtime& rt, value::cref left, value::cref right) { return setwp_str<wp_str::script>(rt, left, right); }
    value setwaypointstatements_array_array(runtime& rt, value::cref left, value::cref right)
    {
        auto r = wp_of(rt, left);
        if (!r) { return {}; }
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 2>{ t_string(), t_string() })) { return {}; }
        auto& wp = wp_data(rt, *r);
        wp.condition = str_of(arr->at(0));
        wp.on_activation = str_of(arr->at(1));
        return {};
    }
    value waypointstatements_array(runtime& rt, value::cref right)
    {
        auto r = wp_of(rt, right, true);
        if (!r) { return std::vector<value>{ ""s, ""s }; }
        auto& wp = wp_data(rt, *r);
        return std::vector<value>{ wp.condition, wp.on_activation };
    }
    value setwaypointcompletionradius_array_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto r = wp_of(rt, left);
        if (!r) { return {}; }
        wp_data(rt, *r).completion_radius = num_of(right);
        return {};
    }
    value waypointcompletionradius_array(runtime& rt, value::cref right)
    {
        auto r = wp_of(rt, right, true);
        if (!r) { return 0.0f; }
        return wp_data(rt, *r).completion_radius;
    }
    value setwaypointtimeout_array_array(runtime& rt, value::cref left, value::cref right)
    {
        auto r = wp_of(rt, left);
        if (!r) { return {}; }
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, t_scalar(), 3)) { return {}; }
        wp_data(rt, *r).timeout = { num_of(arr->at(0)), num_of(arr->at(1)), num_of(arr->at(2)) };
        return {};
    }
    value waypointtimeout_array(runtime& rt, value::cref right)
    {
        auto r = wp_of(rt, right, true);
        if (!r) { return std::vector<value>{ 0.0f, 0.0f, 0.0f }; }
        auto& t = wp_data(rt, *r).timeout;
        return std::vector<value>{ t[0], t[1], t[2] };
    }
    value setwaypointhouseposition_array_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto r = wp_of(rt, left);
        if (!r) { return {}; }
        wp_data(rt, *r).house_position = (int)num_of(right, -1);
        return {};
    }
    value waypointhouseposition_array(runtime& rt, value::cref right)
    {
        auto r = wp_of(rt, right, true);
        if (!r) { return -1.0f; }
        return (float)wp_data(rt, *r).house_position;
    }
    value setwaypointvisible_array_boolean(runtime& rt, value::cref left, value::cref right)
    {
        auto r = wp_of(rt, left);
        if (!r) { return {}; }
        wp_data(rt, *r).visible = bool_of(right);
        return {};
    }
    value waypointvisible_array(runtime& rt, value::cref right)
    {
        auto r = wp_of(rt, right, true);
        if (!r) { return false; }
        return wp_data(rt, *r).visible;
    }
}

namespace
{
    // ======================================================= side relations

    value getfriend_side_side(runtime& rt, value::cref left, value::cref right)
    {
        return session(rt).friendship[left.data<d_side>()->value()][right.data<d_side>()->value()];
    }
    value setfriend_side_array(runtime& rt, value::cref left, value::cref right)
    {
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 2>{ t_side(), t_scalar() })) { return {}; }
        auto from = left.data<d_side>()->value();
        auto to = arr->at(0).data<d_side>()->value();
        session(rt).friendship[from][to] = clamp01(arr->at(1).data<d_scalar, float>());
        return {};
    }

    // ================================================================ flags

    value setflagtexture_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { warn_null(rt); return {}; }
        state(rt, *obj).flag_texture = str_of(right);
        return {};
    }
    value flagtexture_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return ""s; }
        auto it = store(rt).objects.find(obj->netid());
        return it == store(rt).objects.end() ? ""s : it->second.flag_texture;
    }

    // =============================================================== net ids
    //
    // Arma's ids read "<creator>:<id>". Everything here is created by the one
    // machine running the VM, the server (2, see owner); netId keeps the
    // creator whatever setOwner does later, as in Arma. objNull and grpNull
    // are "0:0".

    constexpr const char* net_id_creator = "2";
    std::string net_id_string(size_t id) { return std::string(net_id_creator) + ":" + std::to_string(id); }
    size_t net_id_of(runtime& rt, bool is_group, size_t netid)
    {
        auto& st = store(rt);
        auto& ids = is_group ? st.group_net_ids : st.object_net_ids;
        auto it = ids.find(netid);
        if (it != ids.end()) { return it->second; }
        auto id = st.next_net_id++;
        ids[netid] = id;
        st.net_entities[id] = { is_group, netid };
        return id;
    }
    value netid_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return "0:0"s; }
        return net_id_string(net_id_of(rt, false, obj->netid()));
    }
    value netid_group(runtime& rt, value::cref right)
    {
        auto grp = grp_of(right);
        if (!grp) { return "0:0"s; }
        return net_id_string(net_id_of(rt, true, grp->netid()));
    }
    // The entity a netId string names, if it is one of ours.
    std::optional<units_storage::net_entity> net_entity_of(runtime& rt, const std::string& str)
    {
        auto colon = str.find(':');
        if (colon == std::string::npos || str.substr(0, colon) != net_id_creator) { return std::nullopt; }
        auto digits = str.substr(colon + 1);
        if (digits.empty() || digits.size() > 18 || !std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; }))
        {
            return std::nullopt;
        }
        auto& entities = store(rt).net_entities;
        auto it = entities.find(static_cast<size_t>(std::stoull(digits)));
        if (it == entities.end()) { return std::nullopt; }
        return it->second;
    }
    value objectfromnetid_string(runtime& rt, value::cref right)
    {
        auto entity = net_entity_of(rt, str_of(right));
        if (entity && !entity->is_group)
        {
            for (auto& o : rt.storage<object::object_storage>()) { if (o->netid() == entity->netid) { return obj_value(o); } }
        }
        return obj_value({});
    }
    value groupfromnetid_string(runtime& rt, value::cref right)
    {
        auto entity = net_entity_of(rt, str_of(right));
        if (entity && entity->is_group)
        {
            for (auto& g : rt.storage<group::group_storage>()) { if (g->netid() == entity->netid) { return grp_value(g); } }
        }
        return grp_value({});
    }
}

namespace
{
    // ============================================================ deletion
    //
    // object::destroy and group::destroy call these while the object/group
    // is still alive. Its state is erased here: netids are never reused, so
    // it could never be read again and would only pile up across spawn and
    // despawn cycles.

    // A deleted object's or group's netId names nothing any more.
    void forget_net_id(runtime& rt, std::unordered_map<size_t, size_t>& ids, size_t netid)
    {
        auto it = ids.find(netid);
        if (it == ids.end()) { return; }
        store(rt).net_entities.erase(it->second);
        ids.erase(it);
    }

    void on_object_destroyed(runtime& rt, object& obj)
    {
        auto self = obj.shared_from_this();
        // A deleted crew member leaves its seat, so crew, fullCrew, driver
        // and the others stop listing it.
        if (parent_of(obj)) { unseat(rt, self); }
        // A deleted vehicle leaves its crew standing where it was.
        auto it = store(rt).objects.find(obj.netid());
        if (it != store(rt).objects.end() && obj.is_vehicle())
        {
            std::vector<std::shared_ptr<object>> seated;
            for (auto& s : it->second.seats) { if (auto u = s.unit.lock()) { seated.push_back(u); } }
            for (auto& u : seated) { unseat(rt, u); }
        }
        // A deleted unit is groupless at once: its group re-elects a leader
        // and a deleteGroupWhenEmpty group goes when this was its last unit.
        leave_group(rt, self);
        store(rt).objects.erase(obj.netid());
        forget_net_id(rt, store(rt).object_net_ids, obj.netid());
    }

    void on_group_destroyed(runtime& rt, group& grp)
    {
        store(rt).groups.erase(grp.netid());
        forget_net_id(rt, store(rt).group_net_ids, grp.netid());
    }
}

void sqf::operators::ops_units(sqf::runtime::runtime& runtime)
{
    using namespace sqf::runtime::sqfop;
    using sqf::runtime::t_config;

    runtime.storage<object::object_storage>().on_destroy(on_object_destroyed);
    runtime.storage<group::group_storage>().on_destroy(on_group_destroyed);

    // ---------------------------------------------------------- groups & units
    runtime.register_sqfop(unary("group", t_object(), "Returns the group of a unit (for a vehicle: the group of its effective commander). grpNull for objNull and for objects without a group.", group_object));
    runtime.register_sqfop(unary("leader", t_object(), "Returns the leader of the unit's group: the unit setLeader/selectLeader chose while it is still a member, otherwise the first member. objNull if there is none.", leader_object));
    runtime.register_sqfop(unary("leader", t_group(), "Returns the group leader: the unit setLeader/selectLeader chose while it is still a member, otherwise the first member. objNull for an empty group.", leader_group));
    runtime.register_sqfop(unary("local", t_object(), "Checks if the object is local. Always true in this single-process VM (false for objNull).", local_object));
    runtime.register_sqfop(unary("netId", t_object(), "Returns the object's unique network id \"2:<n>\" (2: created by this machine, the server). Objects and groups share one counter, an id is handed out on the first call and never reused; objNull is \"0:0\".", netid_object));
    runtime.register_sqfop(unary("netId", t_group(), "Returns the group's unique network id \"2:<n>\" (2: created by this machine, the server). Objects and groups share one counter, an id is handed out on the first call and never reused; grpNull is \"0:0\".", netid_group));
    runtime.register_sqfop(unary("objectFromNetId", t_string(), "Returns the object a netId string names, objNull for \"0:0\", unknown ids, groups' ids and deleted objects.", objectfromnetid_string));
    runtime.register_sqfop(unary("groupFromNetId", t_string(), "Returns the group a netId string names, grpNull for \"0:0\", unknown ids, objects' ids and deleted groups.", groupfromnetid_string));
    runtime.register_sqfop(unary("local", t_group(), "Checks if the group is local. Always true in this single-process VM (false for grpNull).", local_group));
    runtime.register_sqfop(unary("name", t_object(), "Returns the name of a unit (setName, otherwise a deterministic \"Unit <netId>\"; the player defaults to profileName). Vehicles return their effective commander's name, \"Error: No unit\" when empty.", name_object));
    runtime.register_sqfop(binary(4, "setName", t_object(), t_string(), "Sets the name of a unit.", setname_object_string));
    runtime.register_sqfop(binary(4, "setName", t_object(), t_array(), "Sets the name of a unit, [fullName, firstName, lastName]; name returns fullName.", setname_object_array));
    runtime.register_sqfop(binary(4, "join", t_array(), t_group(), "Units join the group. Joining grpNull puts each unit in a new group of its old side.", join_any_any));
    runtime.register_sqfop(binary(4, "join", t_array(), t_object(), "Units join the group of the given unit.", join_any_any));
    runtime.register_sqfop(binary(4, "join", t_object(), t_group(), "Unit joins the group.", join_any_any));
    runtime.register_sqfop(binary(4, "join", t_object(), t_object(), "Unit joins the group of the given unit.", join_any_any));
    runtime.register_sqfop(binary(4, "joinSilent", t_array(), t_group(), "Units join the group without radio messages. Joining grpNull puts each unit in a new group of its old side.", join_any_any));
    runtime.register_sqfop(binary(4, "joinSilent", t_array(), t_object(), "Units join the group of the given unit without radio messages.", join_any_any));
    runtime.register_sqfop(binary(4, "joinSilent", t_object(), t_group(), "Unit joins the group without radio messages.", join_any_any));
    runtime.register_sqfop(binary(4, "joinSilent", t_object(), t_object(), "Unit joins the group of the given unit without radio messages.", join_any_any));
    runtime.register_sqfop(binary(4, "setLeader", t_group(), t_object(), "Sets the group leader. The unit must be a member of the group.", setleader_group_object));
    runtime.register_sqfop(unary("createGroup", t_array(), "Creates a new group, [side, deleteWhenEmpty].", creategroup_array));
    runtime.register_sqfop(binary(4, "deleteGroupWhenEmpty", t_group(), t_boolean(), "Marks the group for deletion once its last unit left it (via join/joinSilent).", deletegroupwhenempty_group_boolean));
    runtime.register_sqfop(unary("isGroupDeletedWhenEmpty", t_group(), "Checks if the group is marked to be deleted when empty.", isgroupdeletedwhenempty_group));
    runtime.register_sqfop(nular("allGroups", "Returns all groups, in creation order.", allgroups_));
    runtime.register_sqfop(unary("groups", t_side(), "Returns all groups of the given side.", groups_side));
    runtime.register_sqfop(unary("units", t_side(), "Returns all living, non-agent units of the given side.", units_side));
    runtime.register_sqfop(binary(4, "getFriend", t_side(), t_side(), "side1 getFriend side2: how friendly side1 is to side2 (0..1, below 0.6 is hostile). Starts at Arma's defaults (independent friendly to west) and changes through setFriend; targets [true] reads it to tell enemies.", getfriend_side_side));
    runtime.register_sqfop(binary(4, "setFriend", t_side(), t_array(), "side1 setFriend [side2, value]: sets how friendly side1 is to side2 (clamped to 0..1, below 0.6 is hostile). Only this direction changes.", setfriend_side_array));
    runtime.register_sqfop(nular("allPlayers", "Returns all players: the VM's player object while it is alive.", allplayers_));
    runtime.register_sqfop(nular("playableUnits", "Returns the playable units: the VM's player object while it is alive.", allplayers_));
    runtime.register_sqfop(nular("switchableUnits", "Returns the units the player can switch to: the VM's player object while it is alive.", allplayers_));
    runtime.register_sqfop(nular("playerSide", "Returns the side of the player's group; sideUnknown while the player has no group (join it to one to give it a side).", playerside_));
    runtime.register_sqfop(unary("selectPlayer", t_object(), "Makes the given unit the player object.", selectplayer_object));
    runtime.register_sqfop(nular("allDead", "Returns all dead units and destroyed vehicles.", alldead_));
    runtime.register_sqfop(nular("allDeadMen", "Returns all dead units.", alldeadmen_));
    runtime.register_sqfop(nular("agents", "Returns all agents (createAgent). There is no TEAM_MEMBER type in this VM, so the agent objects themselves are returned.", agents_));
    runtime.register_sqfop(unary("agent", t_object(), "Returns the agent object of a team member. Team members are the agent objects themselves in this VM, so the object is returned.", agent_object));
    runtime.register_sqfop(unary("isAgent", t_object(), "Checks if the object was created by createAgent.", isagent_object));
    runtime.register_sqfop(nular("cursorObject", "Returns the object under the cursor. There is no screen in this headless engine, so this is always objNull.", cursorobject_));
    runtime.register_sqfop(nular("cursorTarget", "Returns the target under the cursor. There is no screen in this headless engine, so this is always objNull.", cursorobject_));
    runtime.register_sqfop(nular("profileName", "Returns the profile name: always \"SQF-VM\".", profilename_));
    runtime.register_sqfop(nular("profileNameSteam", "Returns the Steam profile name: always \"SQF-VM\".", profilename_));

    // ------------------------------------------------------- mission / session
    runtime.register_sqfop(nular("isRemoteExecuted", "True inside code run by remoteExec/remoteExecCall (which run locally in this VM), false otherwise.", isremoteexecuted_));
    runtime.register_sqfop(nular("isRemoteExecutedJIP", "Always false: no client can join later, so nothing runs from a JIP queue.", isremoteexecutedjip_));
    runtime.register_sqfop(nular("remoteExecutedOwner", "Machine id that sent the running remoteExec: 2 (this machine) inside remote-executed code, 0 otherwise.", remoteexecutedowner_));
    runtime.register_sqfop(nular("isMultiplayerSolo", "Always false: this is not a multiplayer session.", ismultiplayersolo_));
    runtime.register_sqfop(nular("briefingName", "Returns the mission's briefing name: always \"SQF-VM\", no mission description is loaded.", briefingname_));
    runtime.register_sqfop(nular("diag_fps", "Returns the frame rate. Nothing renders in this headless engine; a fixed 50 is returned.", diag_fps_));
    runtime.register_sqfop(nular("diag_activeSQFScripts", "Returns [scriptName, fileName, isRunning, currentLine] for every scheduled script.", diag_activesqfscripts_));
    runtime.register_sqfop(unary("serverCommandAvailable", t_string(), "Always false: there is no multiplayer server to run server commands on.", servercommandavailable_string));
    runtime.register_sqfop(unary("admin", t_scalar(), "Always 0 (not an admin): there is no multiplayer session.", admin_scalar));
    runtime.register_sqfop(nular("saveProfileNamespace", "Saves the profile namespace. Nothing is persisted in this VM; a no-op.", saveprofilenamespace_));
    runtime.register_sqfop(unary("getDLCs", t_scalar(), "Returns DLC app ids. No DLC data is loaded, so this is always [].", getdlcs_scalar));
    runtime.register_sqfop(unary("modParams", t_array(), "Returns mod parameters, [modClass, options]. No mods are loaded, so this is always [] (unknown mod).", modparams_array));
    runtime.register_sqfop(unary("configSourceModList", t_config(), "Returns the mods that modified the config. Configs are not loaded from mods here, so this is always [].", configsourcelist_any));
    runtime.register_sqfop(unary("configSourceAddonList", t_config(), "Returns the addons that modified the config. Configs are not loaded from addons here, so this is always [].", configsourcelist_any));
    runtime.register_sqfop(nular("saveGame", "Saves the game. Nothing is persisted in this VM; a no-op.", savegame_));
    runtime.register_sqfop(nular("loadGame", "Loads the last save. Nothing is persisted in this VM; a no-op.", loadgame_));
    runtime.register_sqfop(unary("setTimeMultiplier", t_scalar(), "Sets the time multiplier (0.1 - 120); read back by timeMultiplier. Does not speed up the VM's clock.", settimemultiplier_scalar));
    runtime.register_sqfop(nular("timeMultiplier", "Returns the time multiplier set by setTimeMultiplier (default 1).", timemultiplier_));

    // ------------------------------------------------------------- AI state
    runtime.register_sqfop(binary(4, "setBehaviour", t_object(), t_string(), "Sets the unit's own behaviour (CARELESS, SAFE, AWARE, COMBAT, STEALTH), overriding its group's.", setbehaviour_object));
    runtime.register_sqfop(binary(4, "setBehaviour", t_group(), t_string(), "Sets the group's behaviour (CARELESS, SAFE, AWARE, COMBAT, STEALTH) for the group and all its current units.", setbehaviour_group));
    runtime.register_sqfop(unary("behaviour", t_object(), "Returns the unit's behaviour: its own if set, otherwise its group's (default AWARE).", behaviour_object));
    runtime.register_sqfop(binary(4, "setCombatMode", t_object(), t_string(), "Sets the combat mode (BLUE, GREEN, WHITE, YELLOW, RED) of the unit's group.", setmode_any<group_mode::combat>));
    runtime.register_sqfop(binary(4, "setCombatMode", t_group(), t_string(), "Sets the group's combat mode (BLUE, GREEN, WHITE, YELLOW, RED).", setmode_any<group_mode::combat>));
    runtime.register_sqfop(unary("combatMode", t_object(), "Returns the combat mode of the unit's group (default YELLOW).", getmode_any<group_mode::combat>));
    runtime.register_sqfop(unary("combatMode", t_group(), "Returns the group's combat mode (default YELLOW).", getmode_any<group_mode::combat>));
    runtime.register_sqfop(binary(4, "setFormation", t_object(), t_string(), "Sets the formation of the unit's group.", setmode_any<group_mode::formation>));
    runtime.register_sqfop(binary(4, "setFormation", t_group(), t_string(), "Sets the group's formation.", setmode_any<group_mode::formation>));
    runtime.register_sqfop(unary("formation", t_object(), "Returns the formation of the unit's group (default WEDGE).", getmode_any<group_mode::formation>));
    runtime.register_sqfop(unary("formation", t_group(), "Returns the group's formation (default WEDGE).", getmode_any<group_mode::formation>));
    runtime.register_sqfop(binary(4, "setSpeedMode", t_object(), t_string(), "Sets the speed mode (LIMITED, NORMAL, FULL) of the unit's group.", setmode_any<group_mode::speed>));
    runtime.register_sqfop(binary(4, "setSpeedMode", t_group(), t_string(), "Sets the group's speed mode (LIMITED, NORMAL, FULL).", setmode_any<group_mode::speed>));
    runtime.register_sqfop(unary("speedMode", t_object(), "Returns the speed mode of the unit's group (default NORMAL).", getmode_any<group_mode::speed>));
    runtime.register_sqfop(unary("speedMode", t_group(), "Returns the group's speed mode (default NORMAL).", getmode_any<group_mode::speed>));
    runtime.register_sqfop(binary(4, "setFormDir", t_object(), t_scalar(), "Sets the formation direction of the unit's group. Stored only: no formation is simulated.", setformdir_any));
    runtime.register_sqfop(binary(4, "setFormDir", t_group(), t_scalar(), "Sets the group's formation direction. Stored only: no formation is simulated.", setformdir_any));
    runtime.register_sqfop(binary(4, "enableGunLights", t_group(), t_string(), "Sets the group's gun light mode: \"Auto\", \"ForceOn\" or \"ForceOff\" (case-insensitive). Stored only: there is no AI to switch lights.", enablegunlights_any));
    runtime.register_sqfop(binary(4, "enableGunLights", t_object(), t_string(), "Sets the gun light mode of the unit's group: \"Auto\", \"ForceOn\" or \"ForceOff\" (case-insensitive). Stored only: there is no AI to switch lights.", enablegunlights_any));
    runtime.register_sqfop(binary(4, "enableGunLights", t_group(), t_boolean(), "Legacy form: true is \"ForceOn\", false \"ForceOff\" for the group. Stored only: there is no AI to switch lights.", enablegunlights_any));
    runtime.register_sqfop(binary(4, "enableGunLights", t_object(), t_boolean(), "Legacy form: true is \"ForceOn\", false \"ForceOff\" for the unit's group. Stored only: there is no AI to switch lights.", enablegunlights_any));
    runtime.register_sqfop(binary(4, "setSkill", t_object(), t_scalar(), "Sets the unit's general skill (0..1); all sub-skills follow it.", setskill_object_scalar));
    runtime.register_sqfop(binary(4, "setSkill", t_object(), t_array(), "Sets one sub-skill, [skillName, value].", setskill_object_array));
    runtime.register_sqfop(unary("skill", t_object(), "Returns the unit's general skill (default 0.5).", skill_object));
    runtime.register_sqfop(binary(4, "skill", t_object(), t_string(), "Returns a sub-skill: the value set for it, otherwise the general skill.", skill_object_string));
    runtime.register_sqfop(binary(4, "enableAI", t_object(), t_string(), "Re-enables an AI feature disabled by disableAI (\"ALL\" for all).", enableai_object_string));
    runtime.register_sqfop(binary(4, "checkAIFeature", t_object(), t_string(), "Checks whether an AI feature is enabled for the unit (see enableAI/disableAI).", checkaifeature_object_string));
    runtime.register_sqfop(unary("checkAIFeature", t_string(), "Checks whether an AI feature is enabled globally: always true, nothing disables features mission-wide.", checkaifeature_string));
    runtime.register_sqfop(binary(4, "setUnitPos", t_object(), t_string(), "Sets the unit's stance (UP, DOWN, MIDDLE, AUTO); read back by unitPos and stance.", setunitpos_object_string));
    runtime.register_sqfop(binary(4, "setUnitPosWeak", t_object(), t_string(), "Same as setUnitPos: there is no group leader AI to override it.", setunitpos_object_string));
    runtime.register_sqfop(unary("unitPos", t_object(), "Returns the unit's setUnitPos mode (\"Up\", \"Down\", \"Middle\", \"Auto\").", unitpos_object));
    runtime.register_sqfop(binary(4, "forceSpeed", t_object(), t_scalar(), "Forces the unit's speed. Stored only: nothing moves in this VM.", forcespeed_object_scalar));
    runtime.register_sqfop(binary(4, "limitSpeed", t_object(), t_scalar(), "Limits the unit's speed. Stored only: nothing moves in this VM.", limitspeed_object_scalar));
    runtime.register_sqfop(binary(4, "getSpeed", t_object(), t_string(), "Returns the speed (m/s) for SLOW/NORMAL/FAST. No CfgVehicles speeds are simulated: fixed typical infantry/ground vehicle values.", getspeed_object_string));
    runtime.register_sqfop(binary(4, "forceWalk", t_object(), t_boolean(), "Forces the unit to walk; read back by isForcedWalk.", forcewalk_object_boolean));
    runtime.register_sqfop(unary("isForcedWalk", t_object(), "Checks if forceWalk is set for the unit.", isforcedwalk_object));
    runtime.register_sqfop(binary(4, "allowFleeing", t_object(), t_scalar(), "Sets the unit's courage (0..1). Stored only: there is no morale simulation.", allowfleeing_any));
    runtime.register_sqfop(binary(4, "allowFleeing", t_group(), t_scalar(), "Sets the group's courage (0..1). Stored only: there is no morale simulation.", allowfleeing_any));
    runtime.register_sqfop(unary("fleeing", t_object(), "Checks if the unit is fleeing: always false, there is no morale simulation.", fleeing_object));
    runtime.register_sqfop(binary(4, "stop", t_object(), t_boolean(), "Stops/resumes the unit; read back by stopped.", stop_object_boolean));
    runtime.register_sqfop(unary("stopped", t_object(), "Checks if the unit was stopped with stop.", stopped_object));
    runtime.register_sqfop(binary(4, "setCaptive", t_object(), t_scalar(), "Sets the captive state by number (non-zero is captive); read back by captive/captiveNum.", setcaptive_object_scalar));
    runtime.register_sqfop(unary("captive", t_object(), "Checks if the unit is captive (setCaptive).", captive_object));
    runtime.register_sqfop(unary("captiveNum", t_object(), "Returns the captive number set by setCaptive (0/1 for the boolean form).", captivenum_object));
    runtime.register_sqfop(unary("isDamageAllowed", t_object(), "Checks if the object can take damage (allowDamage).", isdamageallowed_object));
    runtime.register_sqfop(binary(4, "setUnitRank", t_object(), t_string(), "Sets the unit's rank (PRIVATE ... COLONEL).", setunitrank_object_string));
    runtime.register_sqfop(unary("rank", t_object(), "Returns the unit's rank (default PRIVATE).", rank_object));
    runtime.register_sqfop(unary("rankId", t_object(), "Returns the unit's rank as number (0 = PRIVATE ... 6 = COLONEL).", rankid_object));
    runtime.register_sqfop(unary("stance", t_object(), "Returns STAND/CROUCH/PRONE from the unit's setUnitPos mode, UNDEFINED in a vehicle.", stance_object));
    runtime.register_sqfop(unary("lifeState", t_object(), "Returns HEALTHY, INJURED (damage > 0.1), INCAPACITATED (setUnconscious) or DEAD.", lifestate_object));
    runtime.register_sqfop(binary(4, "setUnconscious", t_object(), t_boolean(), "Sets the unit unconscious; lifeState returns INCAPACITATED.", setunconscious_object_boolean));
    runtime.register_sqfop(unary("incapacitatedState", t_object(), "Returns \"UNCONSCIOUS\" for an unconscious unit, \"\" otherwise.", incapacitatedstate_object));
    runtime.register_sqfop(unary("animationState", t_object(), "Returns the unit's current move (switchMove/playMove/playMoveNow, lower case), otherwise the unarmed standing idle.", animationstate_object));
    runtime.register_sqfop(binary(4, "switchMove", t_object(), t_string(), "Switches the unit to the move at once; read back by animationState.", setmove_object_string));
    runtime.register_sqfop(binary(4, "switchMove", t_object(), t_array(), "Switches the unit to the move at once, [move, startTime, blendTime, force]; read back by animationState.", switchmove_object_array));
    runtime.register_sqfop(binary(4, "playMove", t_object(), t_string(), "Plays the move. No animation runs, so it becomes the animationState at once.", setmove_object_string));
    runtime.register_sqfop(binary(4, "playMoveNow", t_object(), t_string(), "Plays the move. No animation runs, so it becomes the animationState at once.", setmove_object_string));
    runtime.register_sqfop(binary(4, "playAction", t_object(), t_string(), "Plays an animation action. Stored only: no animation runs.", setaction_object_string));
    runtime.register_sqfop(binary(4, "playActionNow", t_object(), t_string(), "Plays an animation action. Stored only: no animation runs.", setaction_object_string));
    runtime.register_sqfop(binary(4, "switchAction", t_object(), t_string(), "Switches to an animation action. Stored only: no animation runs.", setaction_object_string));

    // ------------------------------------------------------------- knowledge
    runtime.register_sqfop(binary(4, "reveal", t_object(), t_object(), "Reveals the target to the unit (and its group) with knowledge 1.5.", reveal_any));
    runtime.register_sqfop(binary(4, "reveal", t_object(), t_array(), "Reveals the target to the unit (and its group), [target, accuracy 0..4].", reveal_any));
    runtime.register_sqfop(binary(4, "reveal", t_group(), t_object(), "Reveals the target to the group (and its units) with knowledge 1.5.", reveal_any));
    runtime.register_sqfop(binary(4, "reveal", t_group(), t_array(), "Reveals the target to the group (and its units), [target, accuracy 0..4].", reveal_any));
    runtime.register_sqfop(binary(4, "knowsAbout", t_object(), t_object(), "Returns the unit's knowledge (0..4) of the target. Knowledge only comes from reveal: there are no sensors.", knowsabout_any_object));
    runtime.register_sqfop(binary(4, "knowsAbout", t_group(), t_object(), "Returns the group's knowledge (0..4) of the target. Knowledge only comes from reveal: there are no sensors.", knowsabout_any_object));
    runtime.register_sqfop(binary(4, "knowsAbout", t_side(), t_object(), "Returns the best knowledge (0..4) any group of the side has of the target.", knowsabout_any_object));
    runtime.register_sqfop(binary(4, "forgetTarget", t_object(), t_object(), "Makes the unit's group forget the target.", forgettarget_any_object));
    runtime.register_sqfop(binary(4, "forgetTarget", t_group(), t_object(), "Makes the group forget the target.", forgettarget_any_object));
    runtime.register_sqfop(binary(4, "targetKnowledge", t_object(), t_object(), "Returns [knownByGroup, knownByUnit, lastSeen, lastEndangered, targetSide, positionError, targetPosition] from revealed knowledge.", targetknowledge_object_object));
    runtime.register_sqfop(binary(4, "targets", t_object(), t_array(), "Returns the revealed targets, [enemyOnly, distance, sides, maxAge, alternateCenter].", targets_object_array));
    runtime.register_sqfop(binary(4, "targetsQuery", t_object(), t_array(), "Returns [[accuracy, target, side, type, position, age], ...] for the revealed targets, [targetIgnore, side, type, position, maxAge].", targetsquery_object_array));

    // ------------------------------------------------------- accepted orders
    runtime.register_sqfop(binary(4, "setDestination", t_object(), t_array(), "[position, planningMode, forceReplan]: sets the destination for the unit's path planning. Nothing plans or moves here; it is read back by expectedDestination.", setdestination_object_array));
    runtime.register_sqfop(unary("expectedDestination", t_object(), "Returns [position, planningMode, forceReplan] as last given to setDestination, or [unit position, \"DoNotPlan\", false] before that.", expecteddestination_object));
    runtime.register_sqfop(unary("doStop", t_object(), "Orders the unit to stop. There is no AI to carry orders out; accepted and ignored.", order_noop_unary));
    runtime.register_sqfop(unary("doStop", t_array(), "Orders the units to stop. There is no AI to carry orders out; accepted and ignored.", order_noop_unary));
    for (auto name : { "doFollow", "doTarget", "doFire" })
    {
        runtime.register_sqfop(binary(4, name, t_object(), t_object(), "AI order. There is no AI to carry orders out; accepted and ignored.", order_noop_binary));
        runtime.register_sqfop(binary(4, name, t_array(), t_object(), "AI order. There is no AI to carry orders out; accepted and ignored.", order_noop_binary));
    }
    for (auto name : { "doWatch", "lookAt", "glanceAt" })
    {
        runtime.register_sqfop(binary(4, name, t_object(), t_object(), "AI order. There is no AI to carry orders out; accepted and ignored.", order_noop_binary));
        runtime.register_sqfop(binary(4, name, t_object(), t_array(), "AI order. There is no AI to carry orders out; accepted and ignored.", order_noop_binary));
        runtime.register_sqfop(binary(4, name, t_array(), t_object(), "AI order. There is no AI to carry orders out; accepted and ignored.", order_noop_binary));
        runtime.register_sqfop(binary(4, name, t_array(), t_array(), "AI order. There is no AI to carry orders out; accepted and ignored.", order_noop_binary));
    }
    runtime.register_sqfop(binary(4, "lookAt", t_group(), t_object(), "AI order. There is no AI to carry orders out; accepted and ignored.", order_noop_binary));
    runtime.register_sqfop(binary(4, "lookAt", t_group(), t_array(), "AI order. There is no AI to carry orders out; accepted and ignored.", order_noop_binary));
    runtime.register_sqfop(binary(4, "doFollow", t_group(), t_object(), "AI order. There is no AI to carry orders out; accepted and ignored.", order_noop_binary));
    runtime.register_sqfop(binary(4, "action", t_object(), t_array(), "Makes the unit perform an action (Salute, GetOut, ...). No action is simulated; accepted and ignored.", order_noop_binary));
    runtime.register_sqfop(binary(4, "forceWeaponFire", t_object(), t_array(), "Forces the unit to fire, [muzzle, fireMode]. No weapons are simulated; accepted and ignored.", order_noop_binary));
    runtime.register_sqfop(unary("doGetOut", t_object(), "Orders the unit out of its vehicle. Carried out at once: there is no AI to walk it out.", dogetout_any));
    runtime.register_sqfop(unary("doGetOut", t_array(), "Orders the units out of their vehicles. Carried out at once: there is no AI to walk them out.", dogetout_any));
    runtime.register_sqfop(binary(4, "orderGetIn", t_array(), t_boolean(), "Orders the units into (true) or out of (false) their assigned vehicle seats. Carried out at once.", ordergetin_array_boolean));
    runtime.register_sqfop(binary(4, "allowGetIn", t_array(), t_boolean(), "Allows/forbids the units to get in vehicles. Stored only: there is no AI that would get in.", allowgetin_array_boolean));

    // --------------------------------------------------------- vehicles/crew
    runtime.register_sqfop(unary("effectiveCommander", t_object(), "Returns the vehicle's effective commander: alive commander, else gunner, driver, turret, cargo; the unit itself for units.", effectivecommander_object));
    runtime.register_sqfop(binary(4, "moveInDriver", t_object(), t_object(), "Moves the unit into the driver seat at once (and assigns it there).", movein_role<0>));
    runtime.register_sqfop(binary(4, "moveInGunner", t_object(), t_object(), "Moves the unit into the primary gunner turret at once (and assigns it there).", movein_role<1>));
    runtime.register_sqfop(binary(4, "moveInCommander", t_object(), t_object(), "Moves the unit into the commander turret at once (and assigns it there).", movein_role<2>));
    runtime.register_sqfop(binary(4, "moveInCargo", t_object(), t_object(), "Moves the unit into the first free cargo seat at once (and assigns it there).", moveincargo_object_object));
    runtime.register_sqfop(binary(4, "moveInCargo", t_object(), t_array(), "Moves the unit into the given cargo seat, [vehicle, cargoIndex], at once (and assigns it there).", moveincargo_object_array));
    runtime.register_sqfop(binary(4, "moveInTurret", t_object(), t_array(), "Moves the unit into the turret, [vehicle, turretPath], at once (and assigns it there).", moveinturret_object_array));
    runtime.register_sqfop(unary("createVehicleCrew", t_object(), "Creates the crew of the vehicle: a driver (hasDriver, as LIEUTENANT) and a gunner for every non-FFV turret (hasGunner, as SERGEANT), skipping config dontCreateAI seats, taken seats and cargo, of the vehicle config's crew class (without config the crewman of its side: config side or B_/O_/I_ class prefix, else civilian; the generic layout crews driver, gunner and commander). Crew of an occupied vehicle joins that crew's group, else a new group of the vehicle's side. Returns the crew's group, grpNull when there is none. The vehicle is not added to the group.", createvehiclecrew_object));
    runtime.register_sqfop(binary(4, "createVehicleCrew", t_group(), t_object(), "group createVehicleCrew vehicle: as createVehicleCrew vehicle, with the crew put into the given group. Returns the group, or grpNull when no seat needed crew.", createvehiclecrew_group_object));
    runtime.register_sqfop(binary(4, "createVehicleCrew", t_side(), t_object(), "side createVehicleCrew vehicle: as createVehicleCrew vehicle, with the crew in a new group of the given side. Returns the group, or grpNull when no seat needed crew.", createvehiclecrew_side_object));
    runtime.register_sqfop(binary(4, "moveInAny", t_object(), t_object(), "Moves the unit into the first free, unlocked seat (driver, commander, gunner, turrets, cargo). Returns true on success; false for a locked vehicle or when no seat is free.", moveinany_object_object));
    runtime.register_sqfop(unary("moveOut", t_object(), "Moves the unit out of its vehicle at once; it stands at the vehicle's position. The seat assignment is kept.", moveout_object));
    runtime.register_sqfop(binary(4, "assignAsDriver", t_object(), t_object(), "Assigns the unit as the vehicle's driver (see assignedVehicleRole/orderGetIn).", assignas_role<0>));
    runtime.register_sqfop(binary(4, "assignAsGunner", t_object(), t_object(), "Assigns the unit as the vehicle's gunner.", assignas_role<1>));
    runtime.register_sqfop(binary(4, "assignAsCommander", t_object(), t_object(), "Assigns the unit as the vehicle's commander.", assignas_role<2>));
    runtime.register_sqfop(binary(4, "assignAsCargo", t_object(), t_object(), "Assigns the unit as cargo of the vehicle.", assignas_role<3>));
    runtime.register_sqfop(binary(4, "assignAsCargoIndex", t_object(), t_array(), "Assigns the unit to a cargo seat, [vehicle, cargoIndex].", assignascargoindex_object_array));
    runtime.register_sqfop(binary(4, "assignAsTurret", t_object(), t_array(), "Assigns the unit to a turret, [vehicle, turretPath].", assignasturret_object_array));
    runtime.register_sqfop(unary("assignedVehicle", t_object(), "Returns the vehicle the unit is assigned to, objNull if none.", assignedvehicle_object));
    runtime.register_sqfop(unary("assignedVehicleRole", t_object(), "Returns [] or [\"Driver\"], [\"Turret\", path], [\"Cargo\"] / [\"Cargo\", cargoIndex].", assignedvehiclerole_object));
    runtime.register_sqfop(unary("assignedDriver", t_object(), "Returns the unit assigned as the vehicle's driver, objNull if none.", assigned_role_object<0>));
    runtime.register_sqfop(unary("assignedGunner", t_object(), "Returns the unit assigned as the vehicle's gunner, objNull if none.", assigned_role_object<1>));
    runtime.register_sqfop(unary("assignedCommander", t_object(), "Returns the unit assigned as the vehicle's commander, objNull if none.", assigned_role_object<2>));
    runtime.register_sqfop(unary("assignedCargo", t_object(), "Returns the units assigned as cargo of the vehicle.", assignedcargo_object));
    runtime.register_sqfop(unary("unassignVehicle", t_object(), "Removes the unit's vehicle assignment. The unit is not moved out (no AI would act on it); see moveOut/doGetOut/leaveVehicle.", unassignvehicle_object));
    runtime.register_sqfop(binary(4, "leaveVehicle", t_object(), t_object(), "The unit stops using the vehicle: unassigned and moved out at once.", leavevehicle_any_object));
    runtime.register_sqfop(binary(4, "leaveVehicle", t_group(), t_object(), "The group stops using the vehicle: removed from its vehicles, its units unassigned and moved out at once.", leavevehicle_any_object));
    runtime.register_sqfop(binary(4, "addVehicle", t_group(), t_object(), "Adds the vehicle to the group's vehicles (assignedVehicles).", addvehicle_group_object));
    runtime.register_sqfop(unary("assignedVehicles", t_group(), "Returns the vehicles added to the group with addVehicle.", assignedvehicles_group));
    runtime.register_sqfop(unary("allTurrets", t_object(), "Returns the turret paths of the vehicle (gunner, commander and other turrets, no FFV cargo seats; never the driver [-1]). Seats come from CfgVehicles Turrets when the config is known, otherwise gunner [0] and commander [0,0].", allturrets_object));
    runtime.register_sqfop(unary("allTurrets", t_array(), "allTurrets [vehicle, includeFFV]: every turret path including person (FFV) turrets when true, only non-FFV turrets when false.", allturrets_array));
    runtime.register_sqfop(unary("fullCrew", t_object(), "Returns [[unit, role, cargoIndex, turretPath, isPersonTurret], ...] of the occupied seats. Seats come from CfgVehicles when the vehicle's config is known, otherwise driver, gunner [0], commander [0,0] and 8 cargo seats.", fullcrew_object));
    runtime.register_sqfop(unary("fullCrew", t_array(), "fullCrew [vehicle, type, includeEmpty]: seats of the role (\"\" for all), empty ones with objNull when includeEmpty.", fullcrew_array));
    runtime.register_sqfop(binary(4, "emptyPositions", t_object(), t_string(), "Returns the number of free Driver/Gunner/Commander/Cargo seats.", emptypositions_object_string));
    runtime.register_sqfop(binary(4, "lock", t_object(), t_scalar(), "Sets the vehicle lock state (0 unlocked, 1 default, 2 locked, 3 locked for player).", lock_object_scalar));
    runtime.register_sqfop(binary(4, "lock", t_object(), t_boolean(), "Locks (2) or unlocks (0) the vehicle.", lock_object_boolean));
    runtime.register_sqfop(binary(4, "setVehicleLock", t_object(), t_string(), "Sets the vehicle lock state (UNLOCKED, DEFAULT, LOCKED, LOCKEDPLAYER).", setvehiclelock_object_string));
    runtime.register_sqfop(unary("locked", t_object(), "Returns the vehicle lock state: -1 for objNull, else 0..3 (default 1).", locked_object));
    runtime.register_sqfop(binary(4, "lockCargo", t_object(), t_boolean(), "Locks/unlocks all cargo seats.", lockcargo_object_boolean));
    runtime.register_sqfop(binary(4, "lockCargo", t_object(), t_array(), "Locks/unlocks one cargo seat, [cargoIndex, lock].", lockcargo_object_array));
    runtime.register_sqfop(binary(4, "lockedCargo", t_object(), t_scalar(), "Checks if the cargo seat is locked.", lockedcargo_object_scalar));
    runtime.register_sqfop(binary(4, "lockDriver", t_object(), t_boolean(), "Locks/unlocks the driver seat.", lockdriver_object_boolean));
    runtime.register_sqfop(unary("lockedDriver", t_object(), "Checks if the driver seat is locked.", lockeddriver_object));
    runtime.register_sqfop(binary(4, "lockTurret", t_object(), t_array(), "Locks/unlocks a turret, [turretPath, lock].", lockturret_object_array));
    runtime.register_sqfop(binary(4, "lockedTurret", t_object(), t_array(), "Checks if the turret is locked.", lockedturret_object_array));
    runtime.register_sqfop(binary(4, "engineOn", t_object(), t_boolean(), "Starts/stops the engine. It does not start without fuel or on a wreck.", engineon_object_boolean));
    runtime.register_sqfop(unary("isEngineOn", t_object(), "Checks if the engine runs (stops when fuel runs out or the vehicle is destroyed).", isengineon_object));
    runtime.register_sqfop(binary(4, "setFuel", t_object(), t_scalar(), "Sets the fuel (0..1). Nothing consumes fuel in this VM.", setfuel_object_scalar));
    runtime.register_sqfop(unary("fuel", t_object(), "Returns the fuel (0..1, vehicles start full); 0 for units.", fuel_object));
    runtime.register_sqfop(binary(4, "setFuelCargo", t_object(), t_scalar(), "Sets the fuel cargo (0..1).", setcargores_object_scalar<0>));
    runtime.register_sqfop(unary("getFuelCargo", t_object(), "Returns the fuel cargo (0..1, default 0).", getcargores_object<0>));
    runtime.register_sqfop(binary(4, "setRepairCargo", t_object(), t_scalar(), "Sets the repair cargo (0..1).", setcargores_object_scalar<2>));
    runtime.register_sqfop(unary("getRepairCargo", t_object(), "Returns the repair cargo (0..1, default 0).", getcargores_object<2>));
    runtime.register_sqfop(unary("canMove", t_object(), "Checks if the object can move: alive, and for vehicles no destroyed engine, for units no destroyed legs.", canmove_object));

    // ------------------------------------------------------- damage/hitpoints
    runtime.register_sqfop(binary(4, "setDamage", t_object(), t_array(), "Damages/repairs the object, [damage, useEffects, killer, instigator]. Effects and kill credit have nothing to act on.", setdamage_object_array));
    runtime.register_sqfop(unary("getAllHitPointsDamage", t_object(), "Returns [hitpointNames, selectionNames, damages]. Hitpoints come from the object's CfgVehicles HitPoints when known, else a fixed default set; setDamage sets them all.", getallhitpointsdamage_object));
    runtime.register_sqfop(binary(4, "getHitPointDamage", t_object(), t_string(), "Returns the damage of the hitpoint (0 if unknown).", gethitpointdamage_object_string));
    runtime.register_sqfop(binary(4, "setHitPointDamage", t_object(), t_array(), "Sets the damage of a hitpoint, [name, damage, ...]. A destroyed HitHead/HitBody (units) or HitHull (vehicles) kills the object.", sethitpointdamage_object_array));
    runtime.register_sqfop(binary(4, "getHit", t_object(), t_string(), "Returns the damage of the selection, nil if unknown.", gethit_object_string));
    runtime.register_sqfop(binary(4, "setHit", t_object(), t_array(), "Sets the damage of a selection, [selection, damage, ...].", sethit_object_array));
    runtime.register_sqfop(binary(4, "getHitIndex", t_object(), t_scalar(), "Returns the damage of the hitpoint at the index of getAllHitPointsDamage.", gethitindex_object_scalar));
    runtime.register_sqfop(binary(4, "setHitIndex", t_object(), t_array(), "Sets the damage of the hitpoint at the index of getAllHitPointsDamage, [index, damage, ...].", sethitindex_object_array));

    // -------------------------------------------------------------- animation
    runtime.register_sqfop(binary(4, "animate", t_object(), t_array(), "Animates a model animation, [name, phase, speed]. No animation runs: the phase is reached at once.", animate_object_array));
    runtime.register_sqfop(binary(4, "animateSource", t_object(), t_array(), "Animates an animation source, [source, phase, speed]. No animation runs: the phase is reached at once.", animate_object_array));
    runtime.register_sqfop(binary(4, "animateDoor", t_object(), t_array(), "Animates a door, [door, phase, now]. No animation runs: the phase is reached at once.", animatedoor_object_array));
    runtime.register_sqfop(binary(4, "animationPhase", t_object(), t_string(), "Returns the phase of a model animation (0 if never animated).", animationphase_object_string));
    runtime.register_sqfop(binary(4, "animationSourcePhase", t_object(), t_string(), "Returns the phase of an animation source (0 if never animated).", animationphase_object_string));
    runtime.register_sqfop(binary(4, "doorPhase", t_object(), t_string(), "Returns the phase of a door (0 if never animated).", animationphase_object_string));

    // --------------------------------------------------- visibility/simulation
    runtime.register_sqfop(binary(4, "hideObject", t_object(), t_boolean(), "Hides/shows the object; read back by isObjectHidden.", hideobject_object_boolean));
    runtime.register_sqfop(binary(4, "hideObjectGlobal", t_object(), t_boolean(), "Hides/shows the object; read back by isObjectHidden. Same as hideObject: there is no network.", hideobject_object_boolean));
    runtime.register_sqfop(unary("isObjectHidden", t_object(), "Checks if the object is hidden.", isobjecthidden_object));
    runtime.register_sqfop(binary(4, "enableSimulation", t_object(), t_boolean(), "Enables/disables simulation of the object; read back by simulationEnabled.", enablesimulation_object_boolean));
    runtime.register_sqfop(binary(4, "enableSimulationGlobal", t_object(), t_boolean(), "Enables/disables simulation of the object. Same as enableSimulation: there is no network.", enablesimulation_object_boolean));
    runtime.register_sqfop(unary("simulationEnabled", t_object(), "Checks if the object is simulated (default true, false for simple objects).", simulationenabled_object));
    runtime.register_sqfop(binary(4, "enableDynamicSimulation", t_object(), t_boolean(), "Enables/disables dynamic simulation of the object; read back by dynamicSimulationEnabled.", enabledynamicsimulation_any_boolean));
    runtime.register_sqfop(binary(4, "enableDynamicSimulation", t_group(), t_boolean(), "Enables/disables dynamic simulation of the group; read back by dynamicSimulationEnabled.", enabledynamicsimulation_any_boolean));
    runtime.register_sqfop(unary("dynamicSimulationEnabled", t_object(), "Checks if dynamic simulation is enabled for the object.", dynamicsimulationenabled_any));
    runtime.register_sqfop(unary("dynamicSimulationEnabled", t_group(), "Checks if dynamic simulation is enabled for the group.", dynamicsimulationenabled_any));
    runtime.register_sqfop(binary(4, "triggerDynamicSimulation", t_object(), t_boolean(), "Sets whether the object wakes up dynamically simulated entities; read back by canTriggerDynamicSimulation.", triggerdynamicsimulation_object_boolean));
    runtime.register_sqfop(unary("canTriggerDynamicSimulation", t_object(), "Checks if the object wakes up dynamically simulated entities (default: only the player).", cantriggerdynamicsimulation_object));
    runtime.register_sqfop(binary(4, "setDynamicSimulationDistance", t_string(), t_scalar(), "Sets the activation distance of a category (Group, Vehicle, EmptyVehicle, Prop).", setdynamicsimulationdistance_string_scalar));
    runtime.register_sqfop(binary(4, "setDynamicSimulationDistanceCoef", t_string(), t_scalar(), "Sets the activation distance multiplier of a class (\"IsMoving\", default 2); read back by dynamicSimulationDistanceCoef. Other class names are stored as well.", setdynamicsimulationdistancecoef_string_scalar));
    runtime.register_sqfop(unary("dynamicSimulationDistanceCoef", t_string(), "Returns the activation distance multiplier of a class (\"IsMoving\" defaults to 2, classes never set to 1).", dynamicsimulationdistancecoef_string));
    runtime.register_sqfop(unary("dynamicSimulationDistance", t_string(), "Returns the activation distance of a category (defaults 500/350/250/50).", dynamicsimulationdistance_string));
    runtime.register_sqfop(unary("enableDynamicSimulationSystem", t_boolean(), "Enables/disables the dynamic simulation system; read back by dynamicSimulationSystemEnabled. Nothing is ever frozen by it here.", enabledynamicsimulationsystem_boolean));
    runtime.register_sqfop(nular("dynamicSimulationSystemEnabled", "Checks if the dynamic simulation system is enabled (default false).", dynamicsimulationsystemenabled_));

    // ---------------------------------------------------- other object state
    runtime.register_sqfop(binary(4, "setObjectTexture", t_object(), t_array(), "Sets a texture, [index, texture]; read back by getObjectTextures. Nothing is rendered.", setobjecttexture_object_array));
    runtime.register_sqfop(binary(4, "setObjectTextureGlobal", t_object(), t_array(), "Sets a texture, [index, texture]; read back by getObjectTextures. Same as setObjectTexture: there is no network.", setobjecttexture_object_array));
    runtime.register_sqfop(binary(4, "setFlagTexture", t_object(), t_string(), "Sets the texture of a flag, read back by flagTexture. Without config any object takes one; nothing is rendered.", setflagtexture_object_string));
    runtime.register_sqfop(unary("flagTexture", t_object(), "Returns the flag texture set with setFlagTexture, \"\" until then (no config defaults are read) and for objNull.", flagtexture_object));
    runtime.register_sqfop(unary("getObjectTextures", t_object(), "Returns the textures set with setObjectTexture(Global). No model textures are loaded, so unset ones are \"\" and an untouched object has none.", getobjecttextures_object));
    runtime.register_sqfop(unary("getMass", t_object(), "Returns the mass set by setMass. No PhysX geometry is loaded: defaults to 1000 for vehicles, 80 for units.", getmass_object));
    runtime.register_sqfop(binary(4, "setMass", t_object(), t_scalar(), "Sets the object's mass; read back by getMass.", setmass_object_scalar));
    runtime.register_sqfop(binary(4, "setMass", t_object(), t_array(), "Sets the object's mass, [mass, time] (applied at once); read back by getMass.", setmass_object_array));
    runtime.register_sqfop(unary("getModelInfo", t_object(), "Returns [modelName, modelPath, hasSkeleton, boundingCenter]. No models are loaded: names are \"\", units have a skeleton.", getmodelinfo_object));
    runtime.register_sqfop(unary("createSimpleObject", t_array(), "Creates a simple object, [classOrShape, positionASL, local]. No terrain is loaded, the position is stored as given.", createsimpleobject_array));
    runtime.register_sqfop(unary("isSimpleObject", t_object(), "Checks if the object was created by createSimpleObject.", issimpleobject_object));
    runtime.register_sqfop(unary("actionIDs", t_object(), "Returns the ids of the actions added with addAction (and not removed), [] for objNull.", actionids_object));
    runtime.register_sqfop(unary("removeAllActions", t_object(), "Removes all actions added with addAction.", removeallactions_object));
    runtime.register_sqfop(binary(4, "actionParams", t_object(), t_scalar(), "Returns [title, script, arguments, priority, showWindow, hideOnUse, shortcut, condition, radius, unconscious, textWindowBackground, textWindowForeground, selection, memoryPoint] of an action added with addAction (addAction's defaults for the arguments it was not given). objNull or an unknown id give [\"\", \"\", nil, 1.5, true, true, \"\", \"\", 50, false, \"\", \"\", \"\", \"\"].", actionparams_object_scalar));
    runtime.register_sqfop(binary(4, "setUserActionText", t_object(), t_array(), "[actionId, text, textWindowBackground, textWindowForeground]: changes the title of an action added with addAction (and its window texts); read back by actionParams.", setuseractiontext_object_array));
    runtime.register_sqfop(binary(4, "setOwner", t_object(), t_scalar(), "Transfers ownership to a machine id (>= 2); read back by owner. Returns success.", setowner_object_scalar));
    runtime.register_sqfop(binary(4, "setGroupOwner", t_group(), t_scalar(), "Transfers the group (and its units) to a machine id (>= 2); read back by groupOwner/owner. Returns success.", setgroupowner_group_scalar));
    runtime.register_sqfop(unary("groupOwner", t_group(), "Returns the machine id owning the group (2 unless setGroupOwner changed it).", groupowner_group));
    runtime.register_sqfop(binary(4, "addScore", t_object(), t_scalar(), "Adds to the unit's score; read back by score.", addscore_object_scalar));
    runtime.register_sqfop(binary(4, "addRating", t_object(), t_scalar(), "Adds to the unit's rating; read back by rating.", addrating_object_scalar));
    runtime.register_sqfop(unary("score", t_object(), "Returns the unit's score (addScore).", score_object));
    runtime.register_sqfop(unary("rating", t_object(), "Returns the unit's rating (addRating).", rating_object));
    runtime.register_sqfop(binary(4, "enableFatigue", t_object(), t_boolean(), "Enables/disables fatigue. Disabling resets it to 0 and makes setFatigue ineffective (see getFatigue).", enablefatigue_object_boolean));
    runtime.register_sqfop(binary(4, "setFatigue", t_object(), t_scalar(), "Sets the unit's fatigue (0..1) if fatigue is enabled. Nothing tires units here.", setfatigue_object_scalar));
    runtime.register_sqfop(unary("getFatigue", t_object(), "Returns the unit's fatigue (setFatigue).", getfatigue_object));
    runtime.register_sqfop(binary(4, "groupChat", t_object(), t_string(), "Sends a group radio message. There is no radio here: the text is logged.", chat_any_string<0>));
    runtime.register_sqfop(binary(4, "sideChat", t_object(), t_string(), "Sends a side radio message. There is no radio here: the text is logged.", chat_any_string<1>));
    runtime.register_sqfop(binary(4, "sideChat", t_array(), t_string(), "Sends a side radio message as [side, identity]. There is no radio here: the text is logged.", chat_any_string<1>));
    runtime.register_sqfop(binary(4, "vehicleChat", t_object(), t_string(), "Sends a vehicle radio message. There is no radio here: the text is logged.", chat_any_string<2>));
    runtime.register_sqfop(binary(4, "globalChat", t_object(), t_string(), "Sends a global radio message. There is no radio here: the text is logged.", chat_any_string<3>));
    runtime.register_sqfop(binary(4, "commandChat", t_object(), t_string(), "Sends a command radio message. There is no radio here: the text is logged.", chat_any_string<4>));
    runtime.register_sqfop(binary(4, "disableCollisionWith", t_object(), t_object(), "Disables collisions between two objects. No physics runs here; accepted and ignored.", order_noop_binary));
    runtime.register_sqfop(binary(4, "enableCollisionWith", t_object(), t_object(), "Re-enables collisions between two objects. No physics runs here; accepted and ignored.", order_noop_binary));
    runtime.register_sqfop(binary(4, "addForce", t_object(), t_array(), "Applies a force, [force, position]. No physics runs here; accepted and ignored.", order_noop_binary));
    runtime.register_sqfop(binary(4, "addTorque", t_object(), t_array(), "Applies a torque. No physics runs here; accepted and ignored.", order_noop_binary));
    runtime.register_sqfop(binary(4, "enableWeaponDisassembly", t_object(), t_boolean(), "Enables/disables disassembly of a static weapon. Stored only: nobody can disassemble it here.", enableweapondisassembly_object_boolean));
    runtime.register_sqfop(binary(4, "setLightBrightness", t_object(), t_scalar(), "Sets a light's brightness. Nothing is rendered; stored only.", setlightbrightness_object_scalar));
    runtime.register_sqfop(binary(4, "setConvoySeparation", t_object(), t_scalar(), "Sets the convoy separation. No convoy is driven; stored only.", setconvoyseparation_object_scalar));
    runtime.register_sqfop(binary(4, "setAutonomous", t_object(), t_boolean(), "Sets a UAV/turret autonomous; read back by isAutonomous.", setautonomous_object_boolean));
    runtime.register_sqfop(unary("isAutonomous", t_object(), "Checks if the UAV/turret is autonomous.", isautonomous_object));
    runtime.register_sqfop(unary("face", t_object(), "Returns the unit's face class (setFace). Men default to \"WhiteHead_01\" as no identities are loaded; anything else and objNull give \"\".", face_object));
    runtime.register_sqfop(binary(4, "setFace", t_object(), t_string(), "Sets the face class of a man; read back by face.", setface_object_string));
    runtime.register_sqfop(unary("speaker", t_object(), "Returns the unit's speaker (setSpeaker), \"\" by default: no identities are loaded.", speaker_object));
    runtime.register_sqfop(binary(4, "setSpeaker", t_object(), t_string(), "Sets the unit's speaker; read back by speaker.", setspeaker_object_string));
    runtime.register_sqfop(unary("synchronizedObjects", t_object(), "Returns the objects synchronized in the editor. No editor placement exists, so this is always [].", synchronizedobjects_object));
    runtime.register_sqfop(binary(4, "addCuratorEditableObjects", t_object(), t_array(), "Adds objects editable by the curator, [objects, addCrew]; read back by curatorEditableObjects.", addcuratoreditableobjects_object_array));
    runtime.register_sqfop(binary(4, "removeCuratorEditableObjects", t_object(), t_array(), "Removes objects editable by the curator, [objects, removeCrew].", removecuratoreditableobjects_object_array));
    runtime.register_sqfop(unary("curatorEditableObjects", t_object(), "Returns the objects editable by the curator.", curatoreditableobjects_object));
    runtime.register_sqfop(nular("curatorSelected", "Returns [objects, groups, waypoints, markers] selected in Zeus. There is no Zeus interface, so all are empty.", curatorselected_rt));
    runtime.register_sqfop(nular("allCurators", "Returns all curator logics. Curator modules are editor-only, so this is always [].", allcurators_));
    runtime.register_sqfop(unary("addToRemainsCollector", t_array(), "Registers objects with the garbage collector. Stored only: the collector never runs here.", addtoremainscollector_array));
    runtime.register_sqfop(binary(4, "addResources", t_object(), t_array(), "Adds resources to a team member. There are no team members; accepted and ignored.", addresources_object_array));

    // --------------------------------------------------------------- triggers
    runtime.register_sqfop(unary("createTrigger", t_array(), "Creates a trigger object, [type, position, makeGlobal]. Triggers are never evaluated in this VM: they store their settings but never activate.", createtrigger_array));
    runtime.register_sqfop(binary(4, "setTriggerArea", t_object(), t_array(), "Sets the trigger area, [a, b, angle, isRectangle, c]; read back by triggerArea.", settriggerarea_object_array));
    runtime.register_sqfop(unary("triggerArea", t_object(), "Returns the trigger area [a, b, angle, isRectangle, c].", triggerarea_object));
    runtime.register_sqfop(binary(4, "setTriggerActivation", t_object(), t_array(), "Sets the trigger activation, [by, type, repeating]; read back by triggerActivation.", settriggeractivation_object_array));
    runtime.register_sqfop(unary("triggerActivation", t_object(), "Returns the trigger activation [by, type, repeating].", triggeractivation_object));
    runtime.register_sqfop(binary(4, "setTriggerStatements", t_object(), t_array(), "Sets the trigger statements, [condition, onActivation, onDeactivation]; never evaluated here.", settriggerstatements_object_array));
    runtime.register_sqfop(unary("triggerStatements", t_object(), "Returns the trigger statements [condition, onActivation, onDeactivation].", triggerstatements_object));
    runtime.register_sqfop(binary(4, "setTriggerInterval", t_object(), t_scalar(), "Sets the trigger's condition check interval; read back by triggerInterval.", settriggerinterval_object_scalar));
    runtime.register_sqfop(unary("triggerInterval", t_object(), "Returns the trigger's condition check interval (default 0.5).", triggerinterval_object));
    runtime.register_sqfop(binary(4, "setTriggerText", t_object(), t_string(), "Sets the trigger text; read back by triggerText.", settriggertext_object_string));
    runtime.register_sqfop(unary("triggerText", t_object(), "Returns the trigger text.", triggertext_object));
    runtime.register_sqfop(binary(4, "setTriggerType", t_object(), t_string(), "Sets the trigger type; read back by triggerType.", settriggertype_object_string));
    runtime.register_sqfop(unary("triggerType", t_object(), "Returns the trigger type (default NONE).", triggertype_object));
    runtime.register_sqfop(binary(4, "setTriggerTimeout", t_object(), t_array(), "Sets the trigger timeout, [min, mid, max, interruptible]; read back by triggerTimeout.", settriggertimeout_object_array));
    runtime.register_sqfop(unary("triggerTimeout", t_object(), "Returns the trigger timeout [min, mid, max, interruptible].", triggertimeout_object));
    runtime.register_sqfop(unary("triggerActivated", t_object(), "Checks if the trigger is activated: always false, triggers are never evaluated here.", triggeractivated_object));
    runtime.register_sqfop(unary("list", t_object(), "Returns the objects activating the trigger: always [], triggers are never evaluated here.", list_object));
    runtime.register_sqfop(binary(4, "setSide", t_object(), t_side(), "Sets the side of a trigger (side then reports it).", setside_object_side));

    // -------------------------------------------------------------- waypoints
    runtime.register_sqfop(binary(4, "addWaypoint", t_group(), t_array(), "Adds a waypoint, [center, radius, index, name], and returns [group, index]. Placed exactly on center: there is no random placement.", addwaypoint_group_array));
    runtime.register_sqfop(unary("deleteWaypoint", t_array(), "Deletes the waypoint [group, index]; the waypoints behind it move down one index.", deletewaypoint_array));
    runtime.register_sqfop(unary("waypoints", t_group(), "Returns the group's waypoints [[group, index], ...]. Every group starts with waypoint 0.", waypoints_any));
    runtime.register_sqfop(unary("waypoints", t_object(), "Returns the waypoints of the unit's group.", waypoints_any));
    runtime.register_sqfop(unary("currentWaypoint", t_group(), "Returns the index of the current waypoint (1 for a new group, count waypoints when all are done).", currentwaypoint_group));
    runtime.register_sqfop(binary(4, "setCurrentWaypoint", t_group(), t_array(), "Sets the group's current waypoint. No AI moves towards it.", setcurrentwaypoint_group_array));
    runtime.register_sqfop(binary(4, "lockWP", t_group(), t_boolean(), "Prevents the AI from changing waypoints. Stored only: there is no AI.", lockwp_any_boolean));
    runtime.register_sqfop(binary(4, "lockWP", t_object(), t_boolean(), "Prevents the AI of the unit's group (a vehicle: its effective commander's) from changing waypoints. Stored only: there is no AI.", lockwp_any_boolean));
    runtime.register_sqfop(unary("waypointPosition", t_array(), "Returns the waypoint position ([0,0,0] for an invalid waypoint).", waypointposition_array));
    runtime.register_sqfop(unary("getWPPos", t_array(), "Returns the waypoint position ([0,0,0] for an invalid waypoint).", waypointposition_array));
    runtime.register_sqfop(binary(4, "setWPPos", t_array(), t_array(), "Sets the waypoint position.", setwppos_array_array));
    runtime.register_sqfop(binary(4, "setWaypointPosition", t_array(), t_array(), "Sets the waypoint position, [center, radius]. Placed exactly on center.", setwaypointposition_array_array));
    runtime.register_sqfop(binary(4, "setWaypointType", t_array(), t_string(), "Sets the waypoint type (MOVE, CYCLE, SAD, ...).", setwp_str<wp_str::type>));
    runtime.register_sqfop(unary("waypointType", t_array(), "Returns the waypoint type (default MOVE).", getwp_str<wp_str::type>));
    runtime.register_sqfop(binary(4, "setWaypointSpeed", t_array(), t_string(), "Sets the waypoint speed (UNCHANGED, LIMITED, NORMAL, FULL).", setwp_str<wp_str::speed>));
    runtime.register_sqfop(unary("waypointSpeed", t_array(), "Returns the waypoint speed (default UNCHANGED).", getwp_str<wp_str::speed>));
    runtime.register_sqfop(binary(4, "setWaypointBehaviour", t_array(), t_string(), "Sets the waypoint behaviour (UNCHANGED, CARELESS, SAFE, AWARE, COMBAT, STEALTH).", setwp_str<wp_str::behaviour>));
    runtime.register_sqfop(unary("waypointBehaviour", t_array(), "Returns the waypoint behaviour (default UNCHANGED).", getwp_str<wp_str::behaviour>));
    runtime.register_sqfop(binary(4, "setWaypointCombatMode", t_array(), t_string(), "Sets the waypoint combat mode (NO CHANGE, BLUE, GREEN, WHITE, YELLOW, RED).", setwp_str<wp_str::combat_mode>));
    runtime.register_sqfop(unary("waypointCombatMode", t_array(), "Returns the waypoint combat mode (default NO CHANGE).", getwp_str<wp_str::combat_mode>));
    runtime.register_sqfop(binary(4, "setWaypointFormation", t_array(), t_string(), "Sets the waypoint formation (NO CHANGE, COLUMN, WEDGE, ...).", setwp_str<wp_str::formation>));
    runtime.register_sqfop(unary("waypointFormation", t_array(), "Returns the waypoint formation (default NO CHANGE).", getwp_str<wp_str::formation>));
    runtime.register_sqfop(binary(4, "setWaypointName", t_array(), t_string(), "Sets the waypoint name.", setwp_str<wp_str::name>));
    runtime.register_sqfop(unary("waypointName", t_array(), "Returns the waypoint name.", getwp_str<wp_str::name>));
    runtime.register_sqfop(binary(4, "setWaypointDescription", t_array(), t_string(), "Sets the waypoint description.", setwp_str<wp_str::description>));
    runtime.register_sqfop(unary("waypointDescription", t_array(), "Returns the waypoint description.", getwp_str<wp_str::description>));
    runtime.register_sqfop(binary(4, "setWaypointScript", t_array(), t_string(), "Sets the waypoint script. Never run: waypoints are not completed here.", setwaypointscript_array_string));
    runtime.register_sqfop(unary("waypointScript", t_array(), "Returns the waypoint script.", getwp_str<wp_str::script>));
    runtime.register_sqfop(binary(4, "setWaypointStatements", t_array(), t_array(), "Sets the waypoint statements, [condition, onActivation]. Never evaluated: waypoints are not completed here.", setwaypointstatements_array_array));
    runtime.register_sqfop(unary("waypointStatements", t_array(), "Returns the waypoint statements [condition, onActivation] (default [\"true\", \"\"]).", waypointstatements_array));
    runtime.register_sqfop(binary(4, "setWaypointCompletionRadius", t_array(), t_scalar(), "Sets the waypoint completion radius.", setwaypointcompletionradius_array_scalar));
    runtime.register_sqfop(unary("waypointCompletionRadius", t_array(), "Returns the waypoint completion radius (default 0).", waypointcompletionradius_array));
    runtime.register_sqfop(binary(4, "setWaypointTimeout", t_array(), t_array(), "Sets the waypoint timeout, [min, mid, max].", setwaypointtimeout_array_array));
    runtime.register_sqfop(unary("waypointTimeout", t_array(), "Returns the waypoint timeout [min, mid, max].", waypointtimeout_array));
    runtime.register_sqfop(binary(4, "setWaypointHousePosition", t_array(), t_scalar(), "Sets the waypoint house position.", setwaypointhouseposition_array_scalar));
    runtime.register_sqfop(unary("waypointHousePosition", t_array(), "Returns the waypoint house position (default -1).", waypointhouseposition_array));
    runtime.register_sqfop(binary(4, "setWaypointVisible", t_array(), t_boolean(), "Sets the waypoint visibility.", setwaypointvisible_array_boolean));
    runtime.register_sqfop(unary("waypointVisible", t_array(), "Returns the waypoint visibility (default true).", waypointvisible_array));
}
