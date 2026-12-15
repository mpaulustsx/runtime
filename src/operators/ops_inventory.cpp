#include "ops_inventory.h"
#include "../runtime/value.h"
#include "../runtime/logging.h"
#include "../runtime/runtime.h"
#include "../runtime/sqfop.h"
#include "../runtime/confighost.h"

#include "../runtime/d_string.h"
#include "../runtime/d_scalar.h"
#include "../runtime/d_boolean.h"
#include "../runtime/d_array.h"
#include "d_config.h"

#include "object.h"
#include "d_object.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Inventory model
// ===============
// Every object gets an inv_state in a per-runtime side table keyed by its
// netid (netids are never reused, see object::create), so nothing here has
// to touch sqf::types::object. A state holds:
//  - the object's own cargo (vehicles, crates, and the container objects
//    standing in for a worn uniform/vest/backpack),
//  - the unit loadout: primary/secondary/handgun/binocular weapon slots,
//    each with [muzzle, pointer, optic, bipod] attachments and a loaded
//    magazine per muzzle, the worn uniform/vest/backpack (each a container
//    with its own cargo), headgear, goggles, the six linked item slots and
//    the selected weapon,
//  - vehicle turret weapons/magazines, pylons and the ammo cargo level.
//
// A cargo keeps items grouped by class, magazines individually (each with
// its own ammo count), weapons individually (each with attachments and
// loaded magazines) and nested containers (uniforms/vests/backpacks put in
// a crate, each again with its own cargo).
//
// Classification (which slot linkItem/addWeapon/addPrimaryWeaponItem use,
// whether something is a magazine, the default ammo count, masses and
// container capacities) is read from the loaded config (CfgWeapons,
// CfgMagazines, CfgGlasses, CfgVehicles, CfgMagazineWells) when the class
// is there. The VM usually runs without Arma's config though, so unknown
// classes fall back to naming heuristics (Arma's own naming conventions plus
// the common RHS/CUP/GM/BWA3 patterns) - unknown classes are always
// storable and readable back, and capacity checks pass when nothing is
// known about a mass or a container's maximumLoad.

namespace err = logmessage::runtime;
using namespace sqf::runtime;
using namespace sqf::types;

namespace
{
#pragma region string helpers
    std::string lower(std::string_view s)
    {
        std::string out(s);
        std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        return out;
    }
    bool iequals(std::string_view a, std::string_view b)
    {
        if (a.size() != b.size()) { return false; }
        for (size_t i = 0; i < a.size(); i++)
        {
            if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i])) { return false; }
        }
        return true;
    }
    bool has(const std::string& lc, std::string_view needle) { return lc.find(needle) != std::string::npos; }
    bool has_any(const std::string& lc, std::initializer_list<std::string_view> needles)
    {
        for (auto n : needles) { if (has(lc, n)) { return true; } }
        return false;
    }
    bool starts(const std::string& lc, std::string_view prefix) { return lc.compare(0, prefix.size(), prefix) == 0; }
    bool starts_any(const std::string& lc, std::initializer_list<std::string_view> prefixes)
    {
        for (auto p : prefixes) { if (starts(lc, p)) { return true; } }
        return false;
    }
    bool ends(const std::string& lc, std::string_view suffix)
    {
        return lc.size() >= suffix.size() && lc.compare(lc.size() - suffix.size(), suffix.size(), suffix) == 0;
    }
    bool contains_lower(const std::vector<std::string>& lowered, const std::string& cls)
    {
        auto lc = lower(cls);
        return std::find(lowered.begin(), lowered.end(), lc) != lowered.end();
    }
#pragma endregion

#pragma region value helpers
    std::shared_ptr<object> obj_of(value::cref v)
    {
        auto d = v.data_try<d_object>();
        if (!d) { return {}; }
        return d->value();
    }
    std::string str_of(value::cref v)
    {
        auto s = v.data_try<d_string>();
        return s ? s->value() : std::string();
    }
    float num_of(value::cref v, float def)
    {
        auto s = v.data_try<d_scalar>();
        return s ? s->value() : def;
    }
    bool bool_of(value::cref v, bool def)
    {
        auto b = v.data_try<d_boolean>();
        return b ? (bool)*b : def;
    }
    std::shared_ptr<d_array> arr_of(value::cref v)
    {
        return v.data_try<d_array>();
    }
    value elem(const std::shared_ptr<d_array>& arr, size_t i)
    {
        if (!arr || i >= arr->size()) { return {}; }
        return arr->at(i);
    }
    value array_value(std::vector<value> vec)
    {
        return value(std::make_shared<d_array>(std::move(vec)));
    }
    value strings_value(const std::vector<std::string>& strings)
    {
        std::vector<value> vec;
        vec.reserve(strings.size());
        for (const auto& s : strings) { vec.emplace_back(s); }
        return array_value(std::move(vec));
    }
    value obj_value(const std::shared_ptr<object>& obj)
    {
        if (!obj) { return value(std::make_shared<d_object>()); }
        return value(std::make_shared<d_object>(obj));
    }
#pragma endregion

#pragma region config helpers
    class inventory_config_cache : public sqf::runtime::runtime::datastorage
    {
    public:
        struct root_index
        {
            size_t container_id = config::invalid_id;
            size_t size = 0;
            std::unordered_map<std::string, size_t> children;
        };
        std::unordered_map<std::string, root_index> roots;
    };

    confignav invalid_nav(runtime& rt) { return rt.confighost().root().at(config::invalid_id); }

    // Arma config lookups are case-insensitive, this VM's are not. Walks
    // the class and then its inheritance chain, so that a class's own
    // entry wins over an inherited one whatever their case: at each level
    // the exact name first (the common case, found by one hash lookup up
    // the chain), then that level's own entries case-insensitively.
    confignav cfg_child(runtime& rt, confignav nav, std::string_view key)
    {
        if (nav.empty() || key.empty()) { return invalid_nav(rt); }
        // nearest exact-case match up the chain - but an inherited one only
        // counts once no level below it has the name in another case
        auto exact = nav / std::string(key);
        for (auto cur = nav; !cur.empty(); cur = cur.parent_inherited())
        {
            if (!exact.empty() && exact->id_parent_logical == cur->id) { return exact; }
            auto count = cur->size();
            for (size_t i = 0; i < count; i++)
            {
                auto child = cur.at(i);
                if (!child.empty() && iequals(child->name, key)) { return child; }
            }
        }
        return invalid_nav(rt);
    }

    // Top level classes (CfgWeapons >> X) - those roots hold thousands of
    // children in a real Arma config, so the case-insensitive fallback goes
    // through a lowercase index that is rebuilt whenever the root changes.
    confignav cfg_class(runtime& rt, std::string_view root, const std::string& cls)
    {
        if (cls.empty()) { return invalid_nav(rt); }
        auto r = cfg_child(rt, rt.confighost().root(), root);
        if (r.empty()) { return r; }
        auto exact = r / cls;
        if (!exact.empty()) { return exact; }
        auto& index = rt.storage<inventory_config_cache>().roots[std::string(root)];
        auto container_id = r.deref_config().container_id();
        auto size = r->size();
        if (index.container_id != container_id || index.size != size)
        {
            index.children.clear();
            index.container_id = container_id;
            index.size = size;
            for (size_t i = 0; i < size; i++)
            {
                auto child = r.at(i);
                if (!child.empty()) { index.children.emplace(lower(child->name), i); }
            }
        }
        auto it = index.children.find(lower(cls));
        if (it == index.children.end()) { return invalid_nav(rt); }
        return r.at(it->second);
    }
    std::optional<float> cfg_number(runtime& rt, confignav nav, std::string_view key)
    {
        auto c = cfg_child(rt, nav, key);
        if (c.empty()) { return {}; }
        const auto& v = c->value;
        if (auto s = v.data_try<d_scalar>()) { return s->value(); }
        if (auto b = v.data_try<d_boolean>()) { return (bool)*b ? 1.0f : 0.0f; }
        if (auto s = v.data_try<d_string>())
        {
            try { return std::stof(s->value()); }
            catch (...) { return {}; }
        }
        return {};
    }
    std::string cfg_text(runtime& rt, confignav nav, std::string_view key)
    {
        auto c = cfg_child(rt, nav, key);
        if (c.empty()) { return {}; }
        if (auto s = c->value.data_try<d_string>()) { return s->value(); }
        return {};
    }
    std::vector<std::string> cfg_strings(runtime& rt, confignav nav, std::string_view key)
    {
        std::vector<std::string> out;
        auto c = cfg_child(rt, nav, key);
        if (c.empty()) { return out; }
        if (auto s = c->value.data_try<d_string>()) { out.push_back(s->value()); return out; }
        if (auto arr = c->value.data_try<d_array>())
        {
            for (auto& e : *arr)
            {
                if (auto s = e.data_try<d_string>()) { out.push_back(s->value()); }
            }
        }
        return out;
    }
    std::vector<confignav> cfg_subclasses(runtime& rt, confignav nav)
    {
        std::vector<confignav> out;
        if (nav.empty()) { return out; }
        auto count = nav->size();
        for (size_t i = 0; i < count; i++)
        {
            auto child = nav.at(i);
            if (!child.empty() && child.is_config_class()) { out.push_back(child); }
        }
        return out;
    }
    bool cfg_inherits(runtime& rt, confignav nav, std::string_view base)
    {
        for (auto cur = nav; !cur.empty(); cur = cur.parent_inherited())
        {
            if (iequals(cur->name, base)) { return true; }
        }
        return false;
    }
#pragma endregion

#pragma region classification
    enum class kind
    {
        item, magazine,
        primary, secondary, handgun, binocular, other_weapon,
        muzzle, pointer, optic, bipod,
        uniform, vest, headgear, goggles, backpack,
        map, gps, radio, compass, watch, nvg
    };
    bool is_linked_kind(kind k) { return k == kind::map || k == kind::gps || k == kind::radio || k == kind::compass || k == kind::watch || k == kind::nvg; }

    // getUnitLoadout order of the linked item slots.
    enum linked_slot { LNK_MAP = 0, LNK_GPS = 1, LNK_RADIO = 2, LNK_COMPASS = 3, LNK_WATCH = 4, LNK_NVG = 5, LNK_COUNT = 6 };
    int linked_index(kind k)
    {
        switch (k)
        {
        case kind::map: return LNK_MAP;
        case kind::gps: return LNK_GPS;
        case kind::radio: return LNK_RADIO;
        case kind::compass: return LNK_COMPASS;
        case kind::watch: return LNK_WATCH;
        case kind::nvg: return LNK_NVG;
        default: return -1;
        }
    }

    std::optional<kind> classify_config(runtime& rt, const std::string& cls)
    {
        if (cls.empty()) { return {}; }
        if (!cfg_class(rt, "CfgMagazines", cls).empty()) { return kind::magazine; }
        auto w = cfg_class(rt, "CfgWeapons", cls);
        if (!w.empty())
        {
            auto lc = lower(cls);
            if (lc == "throw" || lc == "put") { return kind::other_weapon; }
            auto sim = lower(cfg_text(rt, w, "simulation"));
            if (sim == "itemmap") { return kind::map; }
            if (sim == "itemcompass") { return kind::compass; }
            if (sim == "itemwatch") { return kind::watch; }
            if (sim == "itemradio") { return kind::radio; }
            if (sim == "itemgps") { return kind::gps; }
            if (sim == "nvgoggles") { return kind::nvg; }
            if (sim == "binocular") { return kind::binocular; }
            auto info = cfg_child(rt, w, "ItemInfo");
            if (!info.empty())
            {
                switch ((int)cfg_number(rt, info, "type").value_or(0))
                {
                case 101: return kind::muzzle;
                case 201: return kind::optic;
                case 301: return kind::pointer;
                case 302: return kind::bipod;
                case 605: return kind::headgear;
                case 616: return kind::nvg;
                case 621: return kind::gps;
                case 701: return kind::vest;
                case 801: return kind::uniform;
                default: break;
                }
            }
            switch ((int)cfg_number(rt, w, "type").value_or(0))
            {
            case 1: return kind::primary;
            case 2: return kind::handgun;
            case 4: return kind::secondary;
            case 4096: return kind::binocular;
            default: return kind::item;
            }
        }
        if (!cfg_class(rt, "CfgGlasses", cls).empty()) { return kind::goggles; }
        auto v = cfg_class(rt, "CfgVehicles", cls);
        if (!v.empty())
        {
            if (cfg_number(rt, v, "isbackpack").value_or(0) == 1 || iequals(cfg_text(rt, v, "vehicleClass"), "Backpacks") || cfg_inherits(rt, v, "Bag_Base"))
            {
                return kind::backpack;
            }
        }
        return {};
    }

    bool binocular_heuristic(const std::string& n)
    {
        return has_any(n, { "binocular", "rangefinder", "laserdesignator", "_bino_", "vector21", "bwa3_vector", "lerca", "pdu4", "ferod", "df7x40" });
    }
    bool weaponish_heuristic(const std::string& n)
    {
        return starts_any(n, { "arifle_", "srifle_", "lmg_", "mmg_", "smg_", "sgun_", "hgun_", "launch_" })
            || has_any(n, { "_arifle_", "_srifle_", "_lmg_", "_mmg_", "_smg_", "_sgun_", "_hgun_", "_launch_", "weap_", "hlc_rifle", "hlc_pistol", "_rifle_" });
    }
    // Weapon slot of something known to be a weapon (addWeapon context).
    kind weapon_slot_heuristic(const std::string& n)
    {
        if (binocular_heuristic(n)) { return kind::binocular; }
        // Exceptions to the patterns below: the PDW2000 is an SMG in the
        // primary slot despite its hgun_ prefix, RHS's standalone M320 and
        // folded-stock Skorpion sit in the handgun slot (unlike the rifles
        // with an M320 underbarrel and the Skorpion with its stock out).
        if (has(n, "pdw2000")) { return kind::primary; }
        if (n == "rhs_weap_m320" || has(n, "savz61_folded")) { return kind::handgun; }
        if (starts(n, "launch_") || has_any(n, { "_launch_", "rpg", "m136", "m72", "fim92", "fim43", "igla", "strela", "rshg", "pzf", "panzerfaust",
            "carlgustav", "carlgustaf", "rgw90", "fliegerfaust", "bunkerfaust", "nlaw", "mraws", "titan", "smaw", "maaws", "javelin", "metis",
            "_at4", "_law", "stinger", "9k38", "9k32" }))
        {
            return kind::secondary;
        }
        if (starts(n, "hgun_") || has_any(n, { "_hgun_", "pistol", "makarov", "glock", "m1911", "_p1_", "_p8", "_p08", "_p38", "_pm_", "pya", "6p9",
            "6p53", "tt33", "cz99", "_pmm", "m712", "m1895", "m1896", "ppk", "webley", "welrod", "_lp1", "type94", "flaregun",
            "revolver", "deagle", "_usp", "_cz75", "_p226" }) || ends(n, "_pm") || ends(n, "_m9"))
        {
            return kind::handgun;
        }
        return kind::primary;
    }
    // Attachment slot from keywords alone, if any of them match.
    std::optional<kind> attachment_keywords(const std::string& n)
    {
        if (has_any(n, { "bipod", "grip", "harris", "swivel", "_rvg", "ffg2", "underbarrel" })) { return kind::bipod; }
        if (has_any(n, { "muzzle", "snds", "silenc", "suppres", "mzls", "flashhider", "flash_hider", "brake", "_dtk", "_tgp", "_pbs", "_pgs",
            "compensat", "rotex", "_nt4", "omega", "sf3p", "sfmb", "_aac_", "ardec", "6p9", "dh520", "_uuk", "_ak5", "sr25s", "m2010s" }))
        {
            return kind::muzzle;
        }
        if (has_any(n, { "optic", "scope", "sight", "acog", "_aco", "arco", "_rco", "mrco", "holo", "eotech", "elcan", "_pso", "pso1", "_pgo", "pgo7",
            "_1p", "okp", "ekp", "kobra", "pkas", "leupold", "m8541", "_t1_", "rx01", "mrds", "compm", "g33", "premier", "zfk", "feroz", "_dms", "lrps",
            "_sos", "hamr", "erco", "_khs", "_mrd", "nightstalker", "_tws", "_nvs", "zo4x", "shortdot", "rsas", "m5xi", "pmii", "l2a2", "susat" }))
        {
            return kind::optic;
        }
        if (has_any(n, { "pointer", "flashlight", "laser", "peq", "_llm", "perst", "zenit", "m952", "_light", "dbal", "varioray" })) { return kind::pointer; }
        return {};
    }
    // Attachment slot for something known to be an attachment: optics are
    // by far the most varied names, so they are the fallback.
    kind attachment_slot_keywords(const std::string& n)
    {
        return attachment_keywords(n).value_or(kind::optic);
    }
    std::optional<kind> attachment_heuristic(const std::string& n)
    {
        if (starts_any(n, { "optic_", "muzzle_", "acc_", "bipod_" }) || has_any(n, { "_optic_", "_muzzle_", "_acc_", "_bipod_" }))
        {
            return attachment_slot_keywords(n);
        }
        return {};
    }
    bool magazine_heuristic(const std::string& n)
    {
        return has_any(n, { "rnd", "_mag", "mag_", "magazine", "grenade", "smokeshell", "smoke_", "_smoke", "chemlight", "flare", "_vog", "vog25",
            "grd40", "vg40", "_shell", "batteries", "battery", "_heat", "heat_", "hedp", "tandem", "_mine", "mine_", "charge", "satchel", "claymore",
            "_ied", "ied_", "_m84", "rgd5", "_rgo", "_buck", "slug", "pellets", "_belt", "drum", "cylinder", "_dm51", "_dm32", "_dm25", "_dm21",
            "ugl_", "_he_", "nlaw_f", "rpg32_", "rpg7_f", "titan_a", "_rocket", "_missile" })
            || ends(n, "_he");
    }
    // 40mm and similar grenade launcher rounds (second muzzle of a rifle).
    bool gl_magazine_heuristic(const std::string& n)
    {
        return has_any(n, { "grenade_shell", "he_grenade", "_vog", "vog25", "grd40", "vg40", "m433", "m441", "m203", "m381", "m397", "m406",
            "m583", "m585", "m651", "m662", "m713", "m714", "m715", "m716", "ugl_", "40mm", "gp25", "_3gl" });
    }
    std::optional<kind> classify_heuristic(const std::string& cls)
    {
        auto n = lower(cls);
        if (n.empty()) { return {}; }
        if (n == "throw" || n == "put") { return kind::other_weapon; }
        if (n == "itemmap") { return kind::map; }
        if (n == "itemcompass") { return kind::compass; }
        if (n == "itemwatch") { return kind::watch; }
        if (n == "itemradio") { return kind::radio; }
        if (n == "itemgps") { return kind::gps; }
        if (binocular_heuristic(n)) { return kind::binocular; }
        if (weaponish_heuristic(n)) { return weapon_slot_heuristic(n); }
        if (auto a = attachment_heuristic(n)) { return a; }
        if (magazine_heuristic(n)) { return kind::magazine; }
        // Arma's own clothing prefixes, also used by CUP (CUP_U_, CUP_V_, ...)
        if (starts(n, "u_") || has(n, "_u_")) { return kind::uniform; }
        if (starts(n, "v_") || has(n, "_v_")) { return kind::vest; }
        if (starts(n, "h_") || has(n, "_h_")) { return kind::headgear; }
        if (starts(n, "g_") || has(n, "_g_")) { return kind::goggles; }
        if ((starts(n, "b_") || has(n, "_b_")) && has_any(n, { "pack", "bag", "carryall", "kitbag", "ruck" })) { return kind::backpack; }
        if (has_any(n, { "nvg", "anpvs", "1pn138", "nightvision", "_pnv" })) { return kind::nvg; }
        if (has(n, "itemmap") || ends(n, "_map")) { return kind::map; }
        if (has_any(n, { "compass", "conat" })) { return kind::compass; }
        if (has_any(n, { "watch", "altimeter" })) { return kind::watch; }
        if (has_any(n, { "gps", "uavterminal", "_terminal", "dagr" })) { return kind::gps; }
        if (has_any(n, { "radio", "anprc", "_prc", "rf7800" })) { return kind::radio; }
        if (has_any(n, { "uniform", "_combat_", "coveralls" })) { return kind::uniform; }
        if (has_any(n, { "vest", "platecarrier", "chestrig", "iotv", "_spc", "6b23", "6b13", "_rig" })) { return kind::vest; }
        if (has_any(n, { "helmet", "headgear", "beret", "_cap", "cap_", "_hat", "hat_", "boonie", "beanie", "6b47", "6b27", "_ach", "_lwh", "altyn" })) { return kind::headgear; }
        if (has_any(n, { "facewear", "goggles", "balaclava", "glasses", "shemag", "bandanna", "_mask", "scarf", "shades" })) { return kind::goggles; }
        if (has_any(n, { "backpack", "carryall", "kitbag", "rucksack", "assaultpack" })) { return kind::backpack; }
        return {};
    }
    std::optional<kind> classify(runtime& rt, const std::string& cls)
    {
        if (auto k = classify_config(rt, cls)) { return k; }
        return classify_heuristic(cls);
    }
    // addWeapon: what to do with a class (weapon slot, linked item, plain item)
    kind classify_for_add_weapon(runtime& rt, const std::string& cls)
    {
        if (auto k = classify_config(rt, cls)) { return *k; }
        auto h = classify_heuristic(cls);
        if (h && (is_linked_kind(*h) || *h == kind::binocular || *h == kind::other_weapon)) { return *h; }
        return weapon_slot_heuristic(lower(cls));
    }
#pragma endregion

#pragma region model
    struct magazine_t
    {
        std::string cls;
        int ammo = 0;
        int capacity = 1;
    };
    struct weapon_t
    {
        std::string cls;
        std::string muzzle;
        std::string pointer;
        std::string optic;
        std::string bipod;
        std::optional<magazine_t> mag;   // primary muzzle
        std::optional<magazine_t> mag2;  // secondary muzzle (grenade launcher)
        bool empty() const { return cls.empty(); }
        bool same_as(const weapon_t& o) const
        {
            auto mag_eq = [](const std::optional<magazine_t>& a, const std::optional<magazine_t>& b)
            {
                if (a.has_value() != b.has_value()) { return false; }
                return !a || (iequals(a->cls, b->cls) && a->ammo == b->ammo);
            };
            return iequals(cls, o.cls) && iequals(muzzle, o.muzzle) && iequals(pointer, o.pointer) && iequals(optic, o.optic)
                && iequals(bipod, o.bipod) && mag_eq(mag, o.mag) && mag_eq(mag2, o.mag2);
        }
    };
    struct cargo_t;
    struct container_t
    {
        std::string cls;
        bool backpack = false;
        std::shared_ptr<cargo_t> cargo;
        // Container object (uniformContainer & co), only created on demand.
        std::shared_ptr<object> obj;
        bool empty() const { return cls.empty(); }
    };
    struct cargo_t
    {
        std::vector<std::pair<std::string, int>> items;
        std::vector<magazine_t> magazines;
        std::vector<weapon_t> weapons;
        std::vector<container_t> containers;
        // maximumLoad, < 0 when unknown (no limit is enforced then)
        float capacity = -1.0f;
    };
    using turret_path = std::vector<int>;
    struct turret_weapon_t
    {
        std::string cls;
        turret_path turret;
    };
    struct turret_magazine_t
    {
        magazine_t mag;
        turret_path turret;
        int id = 0;
    };
    struct pylon_t
    {
        std::string name;
        magazine_t mag;
        turret_path turret;
        std::vector<std::string> hardpoints;
    };
    struct inv_state
    {
        std::shared_ptr<cargo_t> cargo = std::make_shared<cargo_t>();

        weapon_t primary;
        weapon_t secondary;
        weapon_t handgun;
        weapon_t binocular;
        std::vector<std::string> extra_weapons; // Throw, Put
        container_t uniform;
        container_t vest;
        container_t backpack;
        std::string headgear;
        std::string goggles;
        std::array<std::string, LNK_COUNT> linked;
        std::string selected_weapon;
        std::string selected_muzzle;
        // fire mode chosen with selectWeapon [weapon, muzzle, mode] for the
        // selection above; cleared whenever the selection changes
        std::string selected_mode;

        std::vector<turret_weapon_t> turret_weapons;
        std::vector<turret_magazine_t> turret_magazines;
        std::vector<pylon_t> pylons;
        std::optional<float> ammo_cargo;
        int next_magazine_id = 1;
        // Soldiers: createUnit units, and createVehicle'd man classes.
        bool unit = false;
        // The pylons come from config: their number is fixed.
        bool config_pylons = false;
        // The state of a container object (uniformContainer & co): its
        // cargo is the container's, the container entry owns the object.
        bool container_handle = false;

        std::array<container_t*, 3> worn() { return { &uniform, &vest, &backpack }; }
        std::array<weapon_t*, 4> weapons() { return { &primary, &secondary, &handgun, &binocular }; }
    };

    class inventory_storage : public sqf::runtime::runtime::datastorage
    {
    public:
        struct entry
        {
            std::weak_ptr<object> owner;
            std::shared_ptr<inv_state> state;
        };
        std::unordered_map<size_t, entry> states;
        size_t sweep_at = 256;

        // Drops the state of deleted objects. Dropping a unit's state also
        // drops its container objects, whose states go on the next sweep.
        void sweep()
        {
            for (auto it = states.begin(); it != states.end();)
            {
                if (it->second.owner.expired()) { it = states.erase(it); }
                else { ++it; }
            }
            sweep_at = std::max<size_t>(256, states.size() * 2);
        }
        // Every new state goes in here, so that the table cannot grow
        // without bound: replacing a uniform and asking for its container
        // in a loop adds a container state (and its handle) each time,
        // while the replaced ones expire.
        void insert(const std::shared_ptr<object>& obj, std::shared_ptr<inv_state> state)
        {
            if (states.size() >= sweep_at) { sweep(); }
            states[obj->netid()] = { obj, std::move(state) };
        }
    };
#pragma endregion

#pragma region config derived values
    int magazine_capacity(runtime& rt, const std::string& cls, bool* from_config = nullptr)
    {
        if (from_config) { *from_config = false; }
        auto m = cfg_class(rt, "CfgMagazines", cls);
        if (!m.empty())
        {
            if (auto c = cfg_number(rt, m, "count"))
            {
                if (from_config) { *from_config = true; }
                return std::max(0, (int)*c);
            }
        }
        // "30Rnd_65x39_caseless_mag", "rhs_mag_30Rnd_556x45_..."
        auto n = lower(cls);
        for (auto pos = n.find("rnd"); pos != std::string::npos; pos = n.find("rnd", pos + 3))
        {
            size_t start = pos;
            while (start > 0 && std::isdigit((unsigned char)n[start - 1])) { start--; }
            if (start < pos)
            {
                try { return std::max(1, std::stoi(n.substr(start, pos - start))); }
                catch (...) {}
            }
        }
        return 1;
    }
    magazine_t make_magazine(runtime& rt, const std::string& cls, int ammo = -1)
    {
        magazine_t m;
        m.cls = cls;
        bool known = false;
        m.capacity = magazine_capacity(rt, cls, &known);
        m.ammo = ammo < 0 ? m.capacity : ammo;
        if (m.ammo > m.capacity)
        {
            if (known) { m.ammo = m.capacity; }
            else { m.capacity = m.ammo; }
        }
        return m;
    }
    float class_mass(runtime& rt, const std::string& cls)
    {
        if (cls.empty()) { return 0; }
        auto w = cfg_class(rt, "CfgWeapons", cls);
        if (!w.empty())
        {
            auto info = cfg_child(rt, w, "ItemInfo");
            if (auto m = cfg_number(rt, info, "mass")) { return *m; }
            auto slots = cfg_child(rt, w, "WeaponSlotsInfo");
            if (auto m = cfg_number(rt, slots, "mass")) { return *m; }
            return 0;
        }
        for (auto root : { "CfgMagazines", "CfgGlasses", "CfgVehicles" })
        {
            auto c = cfg_class(rt, root, cls);
            if (!c.empty()) { return cfg_number(rt, c, "mass").value_or(0); }
        }
        return 0;
    }
    float weapon_mass(runtime& rt, const weapon_t& w)
    {
        float m = class_mass(rt, w.cls) + class_mass(rt, w.muzzle) + class_mass(rt, w.pointer) + class_mass(rt, w.optic) + class_mass(rt, w.bipod);
        if (w.mag) { m += class_mass(rt, w.mag->cls); }
        if (w.mag2) { m += class_mass(rt, w.mag2->cls); }
        return m;
    }
    float cargo_mass(runtime& rt, const cargo_t& c)
    {
        float m = 0;
        for (const auto& it : c.items) { m += class_mass(rt, it.first) * (float)it.second; }
        for (const auto& mag : c.magazines) { m += class_mass(rt, mag.cls); }
        for (const auto& w : c.weapons) { m += weapon_mass(rt, w); }
        for (const auto& ct : c.containers)
        {
            m += class_mass(rt, ct.cls);
            if (ct.cargo) { m += cargo_mass(rt, *ct.cargo); }
        }
        return m;
    }
    bool cargo_fits(runtime& rt, const cargo_t& c, float extra)
    {
        if (c.capacity < 0 || extra <= 0) { return true; }
        return cargo_mass(rt, c) + extra <= c.capacity + 0.0001f;
    }
    // The CfgVehicles class standing in for a worn/stored container: the
    // backpack class itself, or ItemInfo >> containerClass of a uniform/vest.
    std::string container_vehicle_class(runtime& rt, const std::string& cls, bool backpack)
    {
        if (backpack) { return cls; }
        auto w = cfg_class(rt, "CfgWeapons", cls);
        if (w.empty()) { return {}; }
        return cfg_text(rt, cfg_child(rt, w, "ItemInfo"), "containerClass");
    }
    float container_capacity(runtime& rt, const std::string& cls, bool backpack)
    {
        auto v = cfg_class(rt, "CfgVehicles", container_vehicle_class(rt, cls, backpack));
        if (v.empty()) { return -1; }
        return cfg_number(rt, v, "maximumLoad").value_or(-1);
    }
    std::vector<std::string> weapon_muzzles(runtime& rt, const std::string& weapon)
    {
        auto w = cfg_class(rt, "CfgWeapons", weapon);
        if (w.empty()) { return {}; }
        auto muzzles = cfg_strings(rt, w, "muzzles");
        if (muzzles.empty()) { muzzles.push_back("this"); }
        return muzzles;
    }
    std::string muzzle_name(const std::string& weapon, const std::vector<std::string>& muzzles, size_t index)
    {
        if (index >= muzzles.size() || iequals(muzzles[index], "this")) { return weapon; }
        return muzzles[index];
    }
    // Magazines (magazines[] + magazineWell[]) of a muzzle, spelled as the
    // config spells them, duplicates included.
    std::vector<std::string> muzzle_magazine_classes(runtime& rt, const std::string& weapon, size_t index)
    {
        std::vector<std::string> out;
        auto w = cfg_class(rt, "CfgWeapons", weapon);
        if (w.empty()) { return out; }
        auto muzzles = weapon_muzzles(rt, weapon);
        if (index >= muzzles.size()) { return out; }
        auto m = iequals(muzzles[index], "this") ? w : cfg_child(rt, w, muzzles[index]);
        for (auto& s : cfg_strings(rt, m, "magazines")) { out.push_back(s); }
        for (auto& well : cfg_strings(rt, m, "magazineWell"))
        {
            auto wcfg = cfg_class(rt, "CfgMagazineWells", well);
            if (wcfg.empty()) { continue; }
            auto count = wcfg->size();
            for (size_t i = 0; i < count; i++)
            {
                auto child = wcfg.at(i);
                if (child.empty()) { continue; }
                if (auto arr = child->value.data_try<d_array>())
                {
                    for (auto& e : *arr)
                    {
                        if (auto s = e.data_try<d_string>()) { out.push_back(s->value()); }
                    }
                }
            }
        }
        return out;
    }
    // Lowercased magazines (magazines[] + magazineWell[]) of a muzzle.
    std::vector<std::string> muzzle_magazines(runtime& rt, const std::string& weapon, size_t index)
    {
        auto out = muzzle_magazine_classes(rt, weapon, index);
        for (auto& s : out) { s = lower(s); }
        return out;
    }
#pragma endregion
}

namespace
{
#pragma region cargo operations
    enum class route { item, magazine, weapon, container, backpack };
    route route_of(runtime& rt, const std::string& cls)
    {
        auto k = classify(rt, cls);
        if (!k) { return route::item; }
        switch (*k)
        {
        case kind::magazine: return route::magazine;
        case kind::primary: case kind::secondary: case kind::handgun: case kind::binocular: case kind::other_weapon: return route::weapon;
        case kind::uniform: case kind::vest: return route::container;
        case kind::backpack: return route::backpack;
        default: return route::item;
        }
    }

    void fill_preset_cargo(runtime& rt, cargo_t& cargo, confignav vehicle);

    container_t make_container(runtime& rt, const std::string& cls, bool backpack)
    {
        container_t c;
        c.cls = cls;
        c.backpack = backpack;
        c.cargo = std::make_shared<cargo_t>();
        c.cargo->capacity = container_capacity(rt, cls, backpack);
        if (backpack)
        {
            // Backpack presets (eg. B_AssaultPack_rgr_LAT) come filled.
            fill_preset_cargo(rt, *c.cargo, cfg_class(rt, "CfgVehicles", cls));
        }
        return c;
    }

    void cargo_add_routed(runtime& rt, cargo_t& c, const std::string& cls, int count, route r, int ammo = -1)
    {
        if (cls.empty() || count <= 0) { return; }
        switch (r)
        {
        case route::item:
        {
            auto it = std::find_if(c.items.begin(), c.items.end(), [&cls](const auto& p) { return iequals(p.first, cls); });
            if (it != c.items.end()) { it->second += count; }
            else { c.items.emplace_back(cls, count); }
        } break;
        case route::magazine:
            for (int i = 0; i < count; i++) { c.magazines.push_back(make_magazine(rt, cls, ammo)); }
            break;
        case route::weapon:
            for (int i = 0; i < count; i++) { weapon_t w; w.cls = cls; c.weapons.push_back(w); }
            break;
        case route::container:
            for (int i = 0; i < count; i++) { c.containers.push_back(make_container(rt, cls, false)); }
            break;
        case route::backpack:
            for (int i = 0; i < count; i++) { c.containers.push_back(make_container(rt, cls, true)); }
            break;
        }
    }
    // Adds count x cls, routed by its classification. With check_capacity
    // (the unit commands - the *Cargo commands ignore capacity in Arma too)
    // nothing is added unless everything fits.
    bool cargo_add(runtime& rt, cargo_t& c, const std::string& cls, int count, bool check_capacity, int ammo = -1)
    {
        if (cls.empty() || count <= 0) { return false; }
        if (check_capacity && !cargo_fits(rt, c, class_mass(rt, cls) * (float)count)) { return false; }
        cargo_add_routed(rt, c, cls, count, route_of(rt, cls), ammo);
        return true;
    }
    void fill_preset_cargo(runtime& rt, cargo_t& cargo, confignav vehicle)
    {
        if (vehicle.empty()) { return; }
        struct section { const char* name; const char* key; route r; };
        static const section sections[] = {
            { "TransportItems", "name", route::item },
            { "TransportMagazines", "magazine", route::magazine },
            { "TransportWeapons", "weapon", route::weapon },
            { "TransportBackpacks", "backpack", route::backpack },
        };
        for (const auto& s : sections)
        {
            for (auto& entry : cfg_subclasses(rt, cfg_child(rt, vehicle, s.name)))
            {
                auto cls = cfg_text(rt, entry, s.key);
                auto count = (int)cfg_number(rt, entry, "count").value_or(1);
                if (s.r == route::item) { cargo_add(rt, cargo, cls, count, false); }
                else { cargo_add_routed(rt, cargo, cls, count, s.r); }
            }
        }
    }
    bool cargo_remove_one(cargo_t& c, const std::string& cls)
    {
        auto it = std::find_if(c.items.begin(), c.items.end(), [&cls](const auto& p) { return iequals(p.first, cls); });
        if (it != c.items.end())
        {
            if (--it->second <= 0) { c.items.erase(it); }
            return true;
        }
        auto mit = std::find_if(c.magazines.begin(), c.magazines.end(), [&cls](const auto& m) { return iequals(m.cls, cls); });
        if (mit != c.magazines.end()) { c.magazines.erase(mit); return true; }
        auto wit = std::find_if(c.weapons.begin(), c.weapons.end(), [&cls](const auto& w) { return iequals(w.cls, cls); });
        if (wit != c.weapons.end()) { c.weapons.erase(wit); return true; }
        auto cit = std::find_if(c.containers.begin(), c.containers.end(), [&cls](const auto& ct) { return iequals(ct.cls, cls); });
        if (cit != c.containers.end()) { c.containers.erase(cit); return true; }
        return false;
    }
    int cargo_remove_all(cargo_t& c, const std::string& cls)
    {
        int removed = 0;
        while (cargo_remove_one(c, cls)) { removed++; }
        return removed;
    }
    void cargo_remove_items(cargo_t& c)
    {
        c.items.clear();
        c.containers.erase(std::remove_if(c.containers.begin(), c.containers.end(), [](const auto& ct) { return !ct.backpack; }), c.containers.end());
    }
    template<typename TFn>
    void for_each_magazine(cargo_t& c, TFn fn)
    {
        for (auto& m : c.magazines) { fn(m); }
        for (auto& w : c.weapons)
        {
            if (w.mag) { fn(*w.mag); }
            if (w.mag2) { fn(*w.mag2); }
        }
    }
#pragma endregion

#pragma region state
    void init_unit_from_config(runtime& rt, inv_state& st, confignav unit);
    void init_vehicle_from_config(runtime& rt, inv_state& st, confignav vehicle);

    inv_state& state_of(runtime& rt, const std::shared_ptr<object>& obj)
    {
        auto& storage = rt.storage<inventory_storage>();
        auto it = storage.states.find(obj->netid());
        if (it != storage.states.end()) { return *it->second.state; }
        auto state = std::make_shared<inv_state>();
        storage.insert(obj, state);
        state->unit = !obj->is_vehicle();
        if (!obj->config().is_null())
        {
            auto nav = obj->config().navigate(rt.confighost());
            // A soldier class put down with createVehicle is still a person
            // with a loadout in Arma (just without a brain).
            if (!state->unit)
            {
                state->unit = iequals(cfg_text(rt, nav, "simulation"), "soldier") || cfg_inherits(rt, nav, "CAManBase");
            }
            if (state->unit) { init_unit_from_config(rt, *state, nav); }
            else { init_vehicle_from_config(rt, *state, nav); }
        }
        return *state;
    }
    bool is_unit(runtime& rt, const std::shared_ptr<object>& obj) { return obj && state_of(rt, obj).unit; }

    // uniformContainer & co. These objects are kept out of the object list
    // (allMissionObjects, vehicles, ...) - they only exist as handles onto
    // the container's cargo, which they share with the container entry.
    std::shared_ptr<object> container_object(runtime& rt, container_t& c)
    {
        if (c.empty() || !c.cargo) { return {}; }
        if (c.obj) { return c.obj; }
        config conf;
        auto cls = container_vehicle_class(rt, c.cls, c.backpack);
        auto v = cfg_class(rt, "CfgVehicles", cls);
        if (!v.empty()) { conf = v.deref_config(); }
        auto obj = object::create(rt, conf, true, cls);
        rt.storage<object::object_storage>().erase(obj);
        auto state = std::make_shared<inv_state>();
        state->cargo = c.cargo;
        state->container_handle = true;
        rt.storage<inventory_storage>().insert(obj, state);
        c.obj = obj;
        return obj;
    }
    // Deletes the container objects of a cargo (and of the containers in
    // it): c.obj is their only strong reference, so their handles turn
    // null.
    void drop_container_objects(inventory_storage& storage, cargo_t& cargo);
    void drop_container_object(inventory_storage& storage, container_t& c)
    {
        if (c.obj)
        {
            storage.states.erase(c.obj->netid());
            c.obj.reset();
        }
        if (c.cargo) { drop_container_objects(storage, *c.cargo); }
    }
    void drop_container_objects(inventory_storage& storage, cargo_t& cargo)
    {
        for (auto& ct : cargo.containers) { drop_container_object(storage, ct); }
    }
#pragma endregion

#pragma region unit operations
    weapon_t* weapon_in_slot(inv_state& st, kind k)
    {
        switch (k)
        {
        case kind::primary: return &st.primary;
        case kind::secondary: return &st.secondary;
        case kind::handgun: return &st.handgun;
        case kind::binocular: return &st.binocular;
        default: return nullptr;
        }
    }
    kind slot_kind_of(inv_state& st, const weapon_t* w)
    {
        if (w == &st.primary) { return kind::primary; }
        if (w == &st.secondary) { return kind::secondary; }
        if (w == &st.handgun) { return kind::handgun; }
        return kind::binocular;
    }
    weapon_t* find_weapon(inv_state& st, const std::string& cls)
    {
        if (cls.empty()) { return nullptr; }
        for (auto* w : st.weapons()) { if (!w->empty() && iequals(w->cls, cls)) { return w; } }
        return nullptr;
    }
    bool unit_add_anywhere(runtime& rt, inv_state& st, const std::string& cls, int ammo = -1)
    {
        for (auto* ct : st.worn())
        {
            if (!ct->empty() && cargo_add(rt, *ct->cargo, cls, 1, true, ammo)) { return true; }
        }
        return false;
    }
    bool unit_add_magazine(runtime& rt, inv_state& st, const magazine_t& mag)
    {
        auto mass = class_mass(rt, mag.cls);
        for (auto* ct : st.worn())
        {
            if (!ct->empty() && cargo_fits(rt, *ct->cargo, mass)) { ct->cargo->magazines.push_back(mag); return true; }
        }
        return false;
    }
    void apply_linked_items(runtime& rt, weapon_t& w)
    {
        auto cfg = cfg_class(rt, "CfgWeapons", w.cls);
        for (auto& entry : cfg_subclasses(rt, cfg_child(rt, cfg, "LinkedItems")))
        {
            auto slot = lower(cfg_text(rt, entry, "slot"));
            auto item = cfg_text(rt, entry, "item");
            if (item.empty()) { continue; }
            if (slot == "muzzleslot") { w.muzzle = item; }
            else if (slot == "cowsslot") { w.optic = item; }
            else if (slot == "pointerslot") { w.pointer = item; }
            else if (slot == "underbarrelslot") { w.bipod = item; }
        }
    }
    // Takes the first magazine compatible with the given (lowercased) list
    // out of the unit's uniform, vest or backpack.
    std::optional<magazine_t> take_magazine(inv_state& st, const std::vector<std::string>& compatible)
    {
        if (compatible.empty()) { return {}; }
        for (auto* ct : st.worn())
        {
            if (ct->empty()) { continue; }
            auto& mags = ct->cargo->magazines;
            for (auto it = mags.begin(); it != mags.end(); ++it)
            {
                if (contains_lower(compatible, it->cls))
                {
                    auto m = *it;
                    mags.erase(it);
                    return m;
                }
            }
        }
        return {};
    }
    // Arma loads a freshly added weapon from the unit's inventory. Which
    // magazines fit is only known from config, so without one nothing is
    // loaded automatically.
    void auto_load(runtime& rt, inv_state& st, weapon_t& w)
    {
        auto muzzles = weapon_muzzles(rt, w.cls);
        for (size_t i = 0; i < muzzles.size() && i < 2; i++)
        {
            auto& target = i == 0 ? w.mag : w.mag2;
            if (target) { continue; }
            if (auto m = take_magazine(st, muzzle_magazines(rt, w.cls, i))) { target = m; }
        }
    }
    void unit_wear(runtime& rt, inv_state& st, kind k, const std::string& cls)
    {
        switch (k)
        {
        case kind::uniform: st.uniform = cls.empty() ? container_t{} : make_container(rt, cls, false); break;
        case kind::vest: st.vest = cls.empty() ? container_t{} : make_container(rt, cls, false); break;
        case kind::backpack: st.backpack = cls.empty() ? container_t{} : make_container(rt, cls, true); break;
        case kind::headgear: st.headgear = cls; break;
        case kind::goggles: st.goggles = cls; break;
        default: break;
        }
    }
    void unit_link(runtime& rt, inv_state& st, const std::string& cls)
    {
        if (cls.empty()) { return; }
        auto k = classify(rt, cls);
        if (!k)
        {
            // Nothing is known about the class: keep it in the first free
            // linked slot rather than losing it.
            for (auto& slot : st.linked)
            {
                if (slot.empty()) { slot = cls; return; }
            }
            return;
        }
        auto index = linked_index(*k);
        if (index >= 0) { st.linked[index] = cls; return; }
        switch (*k)
        {
        case kind::headgear: case kind::goggles: case kind::uniform: case kind::vest:
            unit_wear(rt, st, *k, cls);
            break;
        case kind::binocular:
        {
            weapon_t w;
            w.cls = cls;
            st.binocular = w;
        } break;
        default:
            break;
        }
    }
    void unit_add_weapon(runtime& rt, inv_state& st, const std::string& cls)
    {
        if (cls.empty()) { return; }
        auto k = classify_for_add_weapon(rt, cls);
        if (is_linked_kind(k)) { unit_link(rt, st, cls); return; }
        if (k == kind::other_weapon)
        {
            if (std::find_if(st.extra_weapons.begin(), st.extra_weapons.end(), [&cls](const auto& s) { return iequals(s, cls); }) == st.extra_weapons.end())
            {
                st.extra_weapons.push_back(cls);
            }
            return;
        }
        auto* slot = weapon_in_slot(st, k);
        if (!slot)
        {
            // Not a weapon at all (an item, magazine or clothing) - keep it.
            unit_add_anywhere(rt, st, cls);
            return;
        }
        weapon_t w;
        w.cls = cls;
        apply_linked_items(rt, w);
        *slot = w;
        auto_load(rt, st, *slot);
    }

    enum class wslot { none, muzzle, pointer, optic, bipod, mag, mag2 };
    wslot to_wslot(kind k)
    {
        switch (k)
        {
        case kind::muzzle: return wslot::muzzle;
        case kind::pointer: return wslot::pointer;
        case kind::optic: return wslot::optic;
        case kind::bipod: return wslot::bipod;
        default: return wslot::none;
        }
    }
    wslot magazine_muzzle(runtime& rt, const weapon_t& w, kind weapon_kind, const std::string& mag)
    {
        auto muzzles = weapon_muzzles(rt, w.cls);
        if (!muzzles.empty())
        {
            for (size_t i = 0; i < muzzles.size() && i < 2; i++)
            {
                if (contains_lower(muzzle_magazines(rt, w.cls, i), mag)) { return i == 0 ? wslot::mag : wslot::mag2; }
            }
            if (muzzles.size() < 2) { return wslot::mag; }
        }
        if (weapon_kind == kind::primary && gl_magazine_heuristic(lower(mag))) { return wslot::mag2; }
        return wslot::mag;
    }
    wslot weapon_item_slot(runtime& rt, const weapon_t& w, kind weapon_kind, const std::string& cls)
    {
        if (auto k = classify_config(rt, cls))
        {
            if (*k == kind::magazine) { return magazine_muzzle(rt, w, weapon_kind, cls); }
            return to_wslot(*k);
        }
        auto n = lower(cls);
        if (auto a = attachment_heuristic(n)) { return to_wslot(*a); }
        if (magazine_heuristic(n)) { return magazine_muzzle(rt, w, weapon_kind, cls); }
        // Mod attachments without Arma's optic_/acc_/muzzle_ prefixes
        // (gm_feroz24_blk, gm_pgo7v_blk, ...).
        if (auto a = attachment_keywords(n)) { return to_wslot(*a); }
        // Launchers rarely take attachments - an unknown class added to one
        // is most likely its rocket.
        if (weapon_kind == kind::secondary) { return wslot::mag; }
        return to_wslot(attachment_slot_keywords(n));
    }
    void weapon_add_item(runtime& rt, weapon_t& w, kind weapon_kind, const std::string& cls, int ammo = -1, int muzzle = -1)
    {
        if (w.empty() || cls.empty()) { return; }
        auto slot = weapon_item_slot(rt, w, weapon_kind, cls);
        if (muzzle >= 0 && (slot == wslot::mag || slot == wslot::mag2)) { slot = muzzle == 0 ? wslot::mag : wslot::mag2; }
        switch (slot)
        {
        case wslot::muzzle: w.muzzle = cls; break;
        case wslot::pointer: w.pointer = cls; break;
        case wslot::optic: w.optic = cls; break;
        case wslot::bipod: w.bipod = cls; break;
        case wslot::mag: w.mag = make_magazine(rt, cls, ammo); break;
        case wslot::mag2: w.mag2 = make_magazine(rt, cls, ammo); break;
        case wslot::none: break;
        }
    }
    bool weapon_remove_item(weapon_t& w, const std::string& cls)
    {
        if (w.empty() || cls.empty()) { return false; }
        for (auto* s : { &w.muzzle, &w.pointer, &w.optic, &w.bipod })
        {
            if (iequals(*s, cls)) { s->clear(); return true; }
        }
        if (w.mag && iequals(w.mag->cls, cls)) { w.mag.reset(); return true; }
        if (w.mag2 && iequals(w.mag2->cls, cls)) { w.mag2.reset(); return true; }
        return false;
    }
    void unit_remove_weapon(inv_state& st, const std::string& cls)
    {
        if (auto* w = find_weapon(st, cls)) { *w = weapon_t{}; return; }
        auto it = std::find_if(st.extra_weapons.begin(), st.extra_weapons.end(), [&cls](const auto& s) { return iequals(s, cls); });
        if (it != st.extra_weapons.end()) { st.extra_weapons.erase(it); }
    }
    void unit_remove_all_weapons(inv_state& st)
    {
        for (auto* w : st.weapons()) { *w = weapon_t{}; }
        st.extra_weapons.clear();
        st.selected_weapon.clear();
        st.selected_muzzle.clear();
        for (auto* ct : st.worn())
        {
            if (ct->empty()) { continue; }
            ct->cargo->magazines.clear();
            ct->cargo->weapons.clear();
        }
    }
    bool unit_remove_magazine(inv_state& st, const std::string& cls, std::optional<int> ammo)
    {
        auto match = [&](const magazine_t& m) { return iequals(m.cls, cls) && (!ammo || m.ammo == *ammo); };
        for (auto* ct : st.worn())
        {
            if (ct->empty()) { continue; }
            auto& mags = ct->cargo->magazines;
            auto it = std::find_if(mags.begin(), mags.end(), match);
            if (it != mags.end()) { mags.erase(it); return true; }
        }
        for (auto* w : st.weapons())
        {
            if (w->mag && match(*w->mag)) { w->mag.reset(); return true; }
            if (w->mag2 && match(*w->mag2)) { w->mag2.reset(); return true; }
        }
        return false;
    }
    std::string unit_current_weapon(inv_state& st)
    {
        if (!st.selected_weapon.empty())
        {
            if (auto* w = find_weapon(st, st.selected_weapon)) { return w->cls; }
            for (const auto& e : st.extra_weapons) { if (iequals(e, st.selected_weapon)) { return e; } }
        }
        for (auto* w : { &st.primary, &st.handgun, &st.secondary }) { if (!w->empty()) { return w->cls; } }
        return {};
    }
    // Which magazine of a weapon a muzzle name addresses: 0 (the weapon
    // itself), 1 (its second muzzle) or -1.
    int muzzle_index(runtime& rt, const weapon_t& w, const std::string& muzzle)
    {
        if (w.empty()) { return -1; }
        if (iequals(w.cls, muzzle)) { return 0; }
        auto muzzles = weapon_muzzles(rt, w.cls);
        for (size_t i = 1; i < muzzles.size() && i < 2; i++)
        {
            if (iequals(muzzles[i], muzzle)) { return (int)i; }
        }
        return -1;
    }
    std::optional<magazine_t>* unit_muzzle_magazine(runtime& rt, inv_state& st, const std::string& muzzle)
    {
        for (auto* w : st.weapons())
        {
            auto i = muzzle_index(rt, *w, muzzle);
            if (i == 0) { return &w->mag; }
            if (i == 1) { return &w->mag2; }
        }
        return nullptr;
    }
    std::vector<std::string> vehicle_weapon_magazines(runtime& rt, const std::string& weapon)
    {
        auto muzzles = weapon_muzzles(rt, weapon);
        std::vector<std::string> out;
        for (size_t i = 0; i < muzzles.size(); i++)
        {
            auto m = muzzle_magazines(rt, weapon, i);
            out.insert(out.end(), m.begin(), m.end());
        }
        return out;
    }
    turret_magazine_t* vehicle_weapon_magazine(runtime& rt, inv_state& st, const std::string& weapon)
    {
        auto compatible = vehicle_weapon_magazines(rt, weapon);
        for (auto& tm : st.turret_magazines)
        {
            if (contains_lower(compatible, tm.mag.cls)) { return &tm; }
        }
        return nullptr;
    }
    std::string unit_current_magazine(runtime& rt, inv_state& st)
    {
        auto current = unit_current_weapon(st);
        auto* w = find_weapon(st, current);
        if (!w) { return {}; }
        if (!st.selected_muzzle.empty() && muzzle_index(rt, *w, st.selected_muzzle) == 1) { return w->mag2 ? w->mag2->cls : std::string(); }
        return w->mag ? w->mag->cls : std::string();
    }
    std::vector<magazine_t*> unit_all_magazines(inv_state& st)
    {
        std::vector<magazine_t*> out;
        for (auto* w : st.weapons())
        {
            if (w->mag) { out.push_back(&*w->mag); }
            if (w->mag2) { out.push_back(&*w->mag2); }
        }
        for (auto* ct : st.worn())
        {
            if (ct->empty()) { continue; }
            for (auto& m : ct->cargo->magazines) { out.push_back(&m); }
        }
        return out;
    }
    // reload: refills each weapon muzzle whose magazine is gone or empty
    // from a compatible magazine in the inventory (config list, or a
    // magazine of the same class as the empty one when config is missing).
    void unit_reload(runtime& rt, inv_state& st)
    {
        for (auto* w : st.weapons())
        {
            if (w->empty()) { continue; }
            for (size_t i = 0; i < 2; i++)
            {
                auto& target = i == 0 ? w->mag : w->mag2;
                if (target && target->ammo > 0) { continue; }
                auto compatible = muzzle_magazines(rt, w->cls, i);
                if (target) { compatible.push_back(lower(target->cls)); }
                if (auto m = take_magazine(st, compatible)) { target = m; }
            }
        }
    }
    float unit_total_mass(runtime& rt, inv_state& st)
    {
        float m = 0;
        for (auto* w : st.weapons()) { if (!w->empty()) { m += weapon_mass(rt, *w); } }
        for (auto* ct : st.worn())
        {
            if (ct->empty()) { continue; }
            m += class_mass(rt, ct->cls) + cargo_mass(rt, *ct->cargo);
        }
        m += class_mass(rt, st.headgear) + class_mass(rt, st.goggles);
        for (const auto& l : st.linked) { m += class_mass(rt, l); }
        return m;
    }
    float max_soldier_load(runtime& rt)
    {
        auto g = cfg_child(rt, rt.confighost().root(), "CfgInventoryGlobalVariable");
        return cfg_number(rt, g, "maxSoldierLoad").value_or(1000.0f);
    }
    float container_load(runtime& rt, const container_t& ct)
    {
        if (ct.empty() || !ct.cargo || ct.cargo->capacity <= 0) { return 0; }
        return cargo_mass(rt, *ct.cargo) / ct.cargo->capacity;
    }
#pragma endregion

#pragma region config defaults
    void init_unit_from_config(runtime& rt, inv_state& st, confignav unit)
    {
        if (unit.empty()) { return; }
        auto uniform = cfg_text(rt, unit, "uniformClass");
        if (!uniform.empty()) { st.uniform = make_container(rt, uniform, false); }
        auto backpack = cfg_text(rt, unit, "backpack");
        if (!backpack.empty()) { st.backpack = make_container(rt, backpack, true); }
        for (auto& item : cfg_strings(rt, unit, "linkedItems")) { unit_link(rt, st, item); }
        for (auto& item : cfg_strings(rt, unit, "items")) { unit_add_anywhere(rt, st, item); }
        for (auto& mag : cfg_strings(rt, unit, "magazines")) { unit_add_anywhere(rt, st, mag); }
        for (auto& weapon : cfg_strings(rt, unit, "weapons")) { unit_add_weapon(rt, st, weapon); }
    }
    void init_turrets(runtime& rt, inv_state& st, confignav turrets, const turret_path& parent)
    {
        int index = 0;
        for (auto& turret : cfg_subclasses(rt, turrets))
        {
            auto path = parent;
            path.push_back(index++);
            for (auto& w : cfg_strings(rt, turret, "weapons")) { st.turret_weapons.push_back({ w, path }); }
            for (auto& m : cfg_strings(rt, turret, "magazines")) { st.turret_magazines.push_back({ make_magazine(rt, m), path, st.next_magazine_id++ }); }
            init_turrets(rt, st, cfg_child(rt, turret, "Turrets"), path);
        }
    }
    void init_vehicle_from_config(runtime& rt, inv_state& st, confignav vehicle)
    {
        if (vehicle.empty()) { return; }
        st.cargo->capacity = cfg_number(rt, vehicle, "maximumLoad").value_or(-1);
        fill_preset_cargo(rt, *st.cargo, vehicle);
        for (auto& w : cfg_strings(rt, vehicle, "weapons")) { st.turret_weapons.push_back({ w, { -1 } }); }
        for (auto& m : cfg_strings(rt, vehicle, "magazines")) { st.turret_magazines.push_back({ make_magazine(rt, m), { -1 }, st.next_magazine_id++ }); }
        init_turrets(rt, st, cfg_child(rt, vehicle, "Turrets"), {});
        auto pylons = cfg_child(rt, cfg_child(rt, cfg_child(rt, vehicle, "Components"), "TransportPylonsComponent"), "Pylons");
        for (auto& p : cfg_subclasses(rt, pylons))
        {
            pylon_t pylon;
            pylon.name = p->name;
            auto mag = cfg_text(rt, p, "attachment");
            if (!mag.empty()) { pylon.mag = make_magazine(rt, mag); }
            pylon.hardpoints = cfg_strings(rt, p, "hardpoints");
            auto turret = cfg_child(rt, p, "turret");
            if (!turret.empty())
            {
                if (auto arr = turret->value.data_try<d_array>())
                {
                    for (auto& e : *arr) { pylon.turret.push_back((int)num_of(e, -1)); }
                }
            }
            if (pylon.turret.empty()) { pylon.turret = { -1 }; }
            st.pylons.push_back(pylon);
        }
        st.config_pylons = !st.pylons.empty();
    }
#pragma endregion
}

namespace
{
#pragma region sqf values
    struct grouped
    {
        std::vector<std::string> names;
        std::vector<int> counts;
        void add(const std::string& name, int count = 1)
        {
            for (size_t i = 0; i < names.size(); i++)
            {
                if (iequals(names[i], name)) { counts[i] += count; return; }
            }
            names.push_back(name);
            counts.push_back(count);
        }
        value to_value() const
        {
            std::vector<value> c;
            for (auto n : counts) { c.emplace_back(n); }
            return array_value({ strings_value(names), array_value(std::move(c)) });
        }
    };

    value magazine_value(const std::optional<magazine_t>& m, bool full = false)
    {
        if (!m || m->cls.empty()) { return array_value({}); }
        return array_value({ m->cls, full ? m->capacity : m->ammo });
    }
    // getUnitLoadout, weaponsItems and weaponsItemsCargo weapon entry:
    // always 7 elements, [] for a muzzle without a magazine (Arma 1.96+
    // has the second muzzle magazine even for single muzzle weapons).
    value weapon_loadout_value(const weapon_t& w, bool full = false)
    {
        if (w.empty()) { return array_value({}); }
        return array_value({ w.cls, w.muzzle, w.pointer, w.optic, magazine_value(w.mag, full), magazine_value(w.mag2, full), w.bipod });
    }
    // Container contents of the loadout array: [item, count],
    // [container, isBackpack] once per stored uniform/vest/backpack (their
    // own content is not part of it), [magazine, count, ammo], then
    // [[weapon, ...], count].
    value container_contents_value(const cargo_t& c, bool full)
    {
        std::vector<value> out;
        grouped items;
        for (const auto& it : c.items) { items.add(it.first, it.second); }
        for (size_t i = 0; i < items.names.size(); i++) { out.push_back(array_value({ items.names[i], items.counts[i] })); }
        for (const auto& ct : c.containers) { out.push_back(array_value({ ct.cls, ct.backpack })); }
        // magazines grouped by class and ammo count
        std::vector<std::pair<magazine_t, int>> mags;
        for (const auto& m : c.magazines)
        {
            auto ammo = full ? m.capacity : m.ammo;
            auto it = std::find_if(mags.begin(), mags.end(), [&](const auto& p) { return iequals(p.first.cls, m.cls) && p.first.ammo == ammo; });
            if (it != mags.end()) { it->second++; }
            else { auto copy = m; copy.ammo = ammo; mags.emplace_back(copy, 1); }
        }
        for (const auto& p : mags) { out.push_back(array_value({ p.first.cls, p.second, p.first.ammo })); }
        std::vector<std::pair<weapon_t, int>> weapons;
        for (const auto& w : c.weapons)
        {
            auto it = std::find_if(weapons.begin(), weapons.end(), [&](const auto& p) { return p.first.same_as(w); });
            if (it != weapons.end()) { it->second++; }
            else { weapons.emplace_back(w, 1); }
        }
        for (const auto& p : weapons) { out.push_back(array_value({ weapon_loadout_value(p.first, full), p.second })); }
        return array_value(std::move(out));
    }
    value container_loadout_value(const container_t& ct, bool full)
    {
        if (ct.empty()) { return array_value({}); }
        return array_value({ ct.cls, ct.cargo ? container_contents_value(*ct.cargo, full) : array_value({}) });
    }
    value unit_loadout_value(inv_state& st, bool full)
    {
        std::vector<value> linked;
        for (const auto& l : st.linked) { linked.emplace_back(l); }
        return array_value({
            weapon_loadout_value(st.primary, full),
            weapon_loadout_value(st.secondary, full),
            weapon_loadout_value(st.handgun, full),
            container_loadout_value(st.uniform, full),
            container_loadout_value(st.vest, full),
            container_loadout_value(st.backpack, full),
            st.headgear,
            st.goggles,
            weapon_loadout_value(st.binocular, full),
            array_value(std::move(linked))
            });
    }
    std::optional<magazine_t> parse_magazine(runtime& rt, value::cref v)
    {
        auto arr = arr_of(v);
        if (!arr || arr->empty()) { return {}; }
        auto cls = str_of(elem(arr, 0));
        if (cls.empty()) { return {}; }
        auto ammo = elem(arr, 1);
        return make_magazine(rt, cls, ammo.empty() ? -1 : (int)num_of(ammo, -1));
    }
    // [weapon, muzzle, pointer, optic, [mag, ammo], [mag2, ammo], bipod];
    // the 6 element form of older weaponsItems output is accepted as well.
    std::optional<weapon_t> parse_weapon(runtime& rt, value::cref v)
    {
        auto arr = arr_of(v);
        if (!arr || arr->empty()) { return {}; }
        weapon_t w;
        w.cls = str_of(elem(arr, 0));
        if (w.cls.empty()) { return {}; }
        w.muzzle = str_of(elem(arr, 1));
        w.pointer = str_of(elem(arr, 2));
        w.optic = str_of(elem(arr, 3));
        w.mag = parse_magazine(rt, elem(arr, 4));
        auto fifth = elem(arr, 5);
        if (fifth.is<t_string>()) { w.bipod = str_of(fifth); }
        else
        {
            w.mag2 = parse_magazine(rt, fifth);
            w.bipod = str_of(elem(arr, 6));
        }
        return w;
    }
    void apply_contents(runtime& rt, cargo_t& c, value::cref contents)
    {
        auto arr = arr_of(contents);
        if (!arr) { return; }
        for (auto& entry : *arr)
        {
            auto e = arr_of(entry);
            if (!e || e->empty()) { continue; }
            auto first = elem(e, 0);
            auto count_v = elem(e, 1);
            int count = count_v.empty() ? 1 : (int)num_of(count_v, 1);
            if (first.is<t_array>())
            {
                if (auto w = parse_weapon(rt, first))
                {
                    for (int i = 0; i < count; i++) { c.weapons.push_back(*w); }
                }
                continue;
            }
            auto cls = str_of(first);
            if (cls.empty()) { continue; }
            // [container, isBackpack]: one backpack (CfgVehicles) or
            // uniform/vest (CfgWeapons)
            if (count_v.is<t_boolean>())
            {
                cargo_add_routed(rt, c, cls, 1, bool_of(count_v, false) ? route::backpack : route::container);
                continue;
            }
            auto third = elem(e, 2);
            if (third.is<t_scalar>()) { cargo_add_routed(rt, c, cls, count, route::magazine, (int)num_of(third, -1)); }
            else if (third.is<t_boolean>() && bool_of(third, false)) { cargo_add_routed(rt, c, cls, count, route::backpack); }
            else { cargo_add(rt, c, cls, count, false); }
        }
    }
    // Elements that are nil (or missing) keep what the unit has, [] / ""
    // clear the slot, anything else replaces it.
    void unit_set_loadout(runtime& rt, inv_state& st, const std::shared_ptr<d_array>& arr, bool full)
    {
        auto set_weapon = [&](weapon_t& slot, value::cref v)
        {
            if (v.empty()) { return; }
            auto w = parse_weapon(rt, v);
            slot = w ? *w : weapon_t{};
        };
        auto set_container = [&](container_t& slot, value::cref v, bool backpack)
        {
            if (v.empty()) { return; }
            auto a = arr_of(v);
            auto cls = str_of(elem(a, 0));
            if (cls.empty()) { slot = container_t{}; return; }
            slot = make_container(rt, cls, backpack);
            if (backpack)
            {
                // the loadout lists the full content, preset content included
                *slot.cargo = cargo_t{};
                slot.cargo->capacity = container_capacity(rt, cls, true);
            }
            apply_contents(rt, *slot.cargo, elem(a, 1));
        };
        set_weapon(st.primary, elem(arr, 0));
        set_weapon(st.secondary, elem(arr, 1));
        set_weapon(st.handgun, elem(arr, 2));
        set_container(st.uniform, elem(arr, 3), false);
        set_container(st.vest, elem(arr, 4), false);
        set_container(st.backpack, elem(arr, 5), true);
        auto headgear = elem(arr, 6);
        if (!headgear.empty()) { st.headgear = str_of(headgear); }
        auto goggles = elem(arr, 7);
        if (!goggles.empty()) { st.goggles = str_of(goggles); }
        set_weapon(st.binocular, elem(arr, 8));
        auto linked = elem(arr, 9);
        if (!linked.empty())
        {
            auto l = arr_of(linked);
            for (size_t i = 0; i < LNK_COUNT; i++) { st.linked[i] = str_of(elem(l, i)); }
        }
        if (full)
        {
            for (auto* m : unit_all_magazines(st)) { m->ammo = m->capacity; }
        }
    }
    std::vector<std::string> cargo_item_list(const cargo_t& c)
    {
        std::vector<std::string> out;
        for (const auto& it : c.items) { for (int i = 0; i < it.second; i++) { out.push_back(it.first); } }
        for (const auto& ct : c.containers) { if (!ct.backpack) { out.push_back(ct.cls); } }
        return out;
    }
    std::vector<std::string> cargo_magazine_list(const cargo_t& c)
    {
        std::vector<std::string> out;
        for (const auto& m : c.magazines) { out.push_back(m.cls); }
        return out;
    }
    std::vector<std::string> cargo_weapon_list(const cargo_t& c)
    {
        std::vector<std::string> out;
        for (const auto& w : c.weapons) { out.push_back(w.cls); }
        return out;
    }
    std::vector<std::string> cargo_backpack_list(const cargo_t& c)
    {
        std::vector<std::string> out;
        for (const auto& ct : c.containers) { if (ct.backpack) { out.push_back(ct.cls); } }
        return out;
    }
    // uniformItems & co: everything in the container, by class name.
    std::vector<std::string> container_everything(const container_t& ct)
    {
        std::vector<std::string> out;
        if (ct.empty() || !ct.cargo) { return out; }
        out = cargo_item_list(*ct.cargo);
        for (auto& s : cargo_weapon_list(*ct.cargo)) { out.push_back(s); }
        for (auto& s : cargo_magazine_list(*ct.cargo)) { out.push_back(s); }
        for (auto& s : cargo_backpack_list(*ct.cargo)) { out.push_back(s); }
        return out;
    }
    value magazines_ammo_value(const std::vector<magazine_t>& mags)
    {
        std::vector<value> out;
        for (const auto& m : mags) { out.push_back(array_value({ m.cls, m.ammo })); }
        return array_value(std::move(out));
    }
    turret_path parse_turret(value::cref v)
    {
        turret_path path;
        if (auto arr = arr_of(v))
        {
            for (auto& e : *arr) { path.push_back((int)num_of(e, -1)); }
        }
        else if (v.is<t_scalar>()) { path.push_back((int)num_of(v, -1)); }
        if (path.empty()) { path.push_back(-1); }
        return path;
    }
    value turret_value(const turret_path& path)
    {
        std::vector<value> v;
        for (auto i : path) { v.emplace_back(i); }
        return array_value(std::move(v));
    }
    // Pylons are addressed by 1-based index or by name. Without config
    // nothing defines a pylon list, so setting an index past the end grows it.
    int pylon_index(inv_state& st, value::cref v, bool grow)
    {
        if (v.is<t_scalar>())
        {
            int index = (int)num_of(v, 0) - 1;
            if (index < 0) { return -1; }
            if (index >= (int)st.pylons.size())
            {
                if (!grow) { return -1; }
                while ((int)st.pylons.size() <= index)
                {
                    pylon_t p;
                    p.name = "pylon" + std::to_string(st.pylons.size() + 1);
                    p.mag.capacity = 0;
                    p.turret = { -1 };
                    st.pylons.push_back(p);
                }
            }
            return index;
        }
        auto name = str_of(v);
        for (size_t i = 0; i < st.pylons.size(); i++)
        {
            if (iequals(st.pylons[i].name, name)) { return (int)i; }
        }
        return -1;
    }
    value compatible_pylon_magazines(runtime& rt, const std::vector<std::string>& hardpoints)
    {
        std::vector<std::string> out;
        if (hardpoints.empty()) { return strings_value(out); }
        std::vector<std::string> lowered;
        for (auto& h : hardpoints) { lowered.push_back(lower(h)); }
        auto mags = cfg_child(rt, rt.confighost().root(), "CfgMagazines");
        for (auto& m : cfg_subclasses(rt, mags))
        {
            for (auto& h : cfg_strings(rt, m, "hardpoints"))
            {
                if (contains_lower(lowered, h)) { out.push_back(m->name); break; }
            }
        }
        return strings_value(out);
    }
    std::vector<std::string> config_pylon_hardpoints(runtime& rt, confignav vehicle, value::cref pylon)
    {
        auto pylons = cfg_subclasses(rt, cfg_child(rt, cfg_child(rt, cfg_child(rt, vehicle, "Components"), "TransportPylonsComponent"), "Pylons"));
        if (pylon.is<t_scalar>())
        {
            auto index = (int)num_of(pylon, 0) - 1;
            if (index < 0 || index >= (int)pylons.size()) { return {}; }
            return cfg_strings(rt, pylons[index], "hardpoints");
        }
        auto name = str_of(pylon);
        for (auto& p : pylons)
        {
            if (iequals(p->name, name)) { return cfg_strings(rt, p, "hardpoints"); }
        }
        return {};
    }
#pragma endregion
}

namespace
{
#pragma region unit getters
    value weapon_items4(const weapon_t& w)
    {
        return array_value({ w.muzzle, w.pointer, w.optic, w.bipod });
    }
    value weapon_magazines(const weapon_t& w)
    {
        std::vector<std::string> out;
        if (w.mag) { out.push_back(w.mag->cls); }
        if (w.mag2) { out.push_back(w.mag2->cls); }
        return strings_value(out);
    }
    template<weapon_t inv_state::* Slot>
    value slot_weapon(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return ""; }
        return (state_of(rt, obj).*Slot).cls;
    }
    template<weapon_t inv_state::* Slot>
    value slot_items(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return array_value({}); }
        return weapon_items4(state_of(rt, obj).*Slot);
    }
    template<weapon_t inv_state::* Slot>
    value slot_magazines(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return array_value({}); }
        return weapon_magazines(state_of(rt, obj).*Slot);
    }
    template<container_t inv_state::* Slot>
    value worn_class(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return ""; }
        return (state_of(rt, obj).*Slot).cls;
    }
    template<container_t inv_state::* Slot>
    value worn_container(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return obj_value({}); }
        return obj_value(container_object(rt, state_of(rt, obj).*Slot));
    }
    template<container_t inv_state::* Slot>
    value worn_items(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return array_value({}); }
        return strings_value(container_everything(state_of(rt, obj).*Slot));
    }
    template<container_t inv_state::* Slot>
    value worn_magazines(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return array_value({}); }
        auto& ct = state_of(rt, obj).*Slot;
        if (ct.empty()) { return array_value({}); }
        return strings_value(cargo_magazine_list(*ct.cargo));
    }
    template<container_t inv_state::* Slot>
    value worn_load(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return 0; }
        return container_load(rt, state_of(rt, obj).*Slot);
    }
    template<container_t inv_state::* Slot>
    value worn_remove(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (obj) { state_of(rt, obj).*Slot = container_t{}; }
        return {};
    }
    template<std::string inv_state::* Slot>
    value string_slot(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return ""; }
        return state_of(rt, obj).*Slot;
    }
    template<std::string inv_state::* Slot>
    value string_slot_remove(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (obj) { (state_of(rt, obj).*Slot).clear(); }
        return {};
    }
    template<weapon_t inv_state::* Slot>
    value slot_remove_items(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return {}; }
        auto& w = state_of(rt, obj).*Slot;
        w.muzzle.clear(); w.pointer.clear(); w.optic.clear(); w.bipod.clear();
        w.mag.reset(); w.mag2.reset();
        return {};
    }
    value hmd_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return ""; }
        return state_of(rt, obj).linked[LNK_NVG];
    }
    value items_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return array_value({}); }
        std::vector<std::string> out;
        for (auto* ct : state_of(rt, obj).worn())
        {
            if (ct->empty()) { continue; }
            for (auto& s : cargo_item_list(*ct->cargo)) { out.push_back(s); }
        }
        return strings_value(out);
    }
    value itemswithmagazines_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return array_value({}); }
        std::vector<std::string> out;
        auto& st = state_of(rt, obj);
        for (auto* ct : st.worn())
        {
            if (ct->empty()) { continue; }
            for (auto& s : cargo_item_list(*ct->cargo)) { out.push_back(s); }
        }
        for (auto* ct : st.worn())
        {
            if (ct->empty()) { continue; }
            for (auto& s : cargo_magazine_list(*ct->cargo)) { out.push_back(s); }
        }
        return strings_value(out);
    }
    // The unit forms leave empty magazines stored in the uniform, vest and
    // backpack out unless include_empty is set (loaded ones always count
    // for magazinesAmmoFull); a vehicle's turret magazines are all listed.
    value magazines_value(runtime& rt, const std::shared_ptr<object>& obj, bool include_empty)
    {
        if (!obj) { return array_value({}); }
        auto& st = state_of(rt, obj);
        std::vector<std::string> out;
        if (!is_unit(rt, obj))
        {
            for (auto& tm : st.turret_magazines) { out.push_back(tm.mag.cls); }
            return strings_value(out);
        }
        for (auto* ct : st.worn())
        {
            if (ct->empty()) { continue; }
            for (auto& m : ct->cargo->magazines) { if (include_empty || m.ammo > 0) { out.push_back(m.cls); } }
        }
        return strings_value(out);
    }
    value magazinesammo_value(runtime& rt, const std::shared_ptr<object>& obj, bool include_empty)
    {
        if (!obj) { return array_value({}); }
        auto& st = state_of(rt, obj);
        std::vector<magazine_t> mags;
        if (!is_unit(rt, obj))
        {
            for (auto& tm : st.turret_magazines) { mags.push_back(tm.mag); }
            return magazines_ammo_value(mags);
        }
        for (auto* ct : st.worn())
        {
            if (ct->empty()) { continue; }
            for (auto& m : ct->cargo->magazines) { if (include_empty || m.ammo > 0) { mags.push_back(m); } }
        }
        return magazines_ammo_value(mags);
    }
    // [class, ammo, loaded, type, location]: type is the weapon type the
    // magazine is loaded in (1 primary, 2 handgun, 4 secondary, 4096
    // binocular) or -1, location is the muzzle or Uniform/Vest/Backpack.
    value magazinesammofull_value(runtime& rt, const std::shared_ptr<object>& obj, bool include_empty)
    {
        if (!obj) { return array_value({}); }
        auto& st = state_of(rt, obj);
        std::vector<value> out;
        if (!is_unit(rt, obj))
        {
            for (auto& tm : st.turret_magazines) { out.push_back(array_value({ tm.mag.cls, tm.mag.ammo, false, -1, "" })); }
            return array_value(std::move(out));
        }
        std::pair<weapon_t*, int> weapons[] = { { &st.primary, 1 }, { &st.handgun, 2 }, { &st.secondary, 4 }, { &st.binocular, 4096 } };
        for (auto& [w, type] : weapons)
        {
            if (w->empty()) { continue; }
            auto muzzles = weapon_muzzles(rt, w->cls);
            if (w->mag) { out.push_back(array_value({ w->mag->cls, w->mag->ammo, true, type, muzzle_name(w->cls, muzzles, 0) })); }
            if (w->mag2) { out.push_back(array_value({ w->mag2->cls, w->mag2->ammo, true, type, muzzle_name(w->cls, muzzles, 1) })); }
        }
        std::pair<container_t*, const char*> worn[] = { { &st.uniform, "Uniform" }, { &st.vest, "Vest" }, { &st.backpack, "Backpack" } };
        for (auto& [ct, location] : worn)
        {
            if (ct->empty()) { continue; }
            for (auto& m : ct->cargo->magazines)
            {
                if (include_empty || m.ammo > 0) { out.push_back(array_value({ m.cls, m.ammo, false, -1, location })); }
            }
        }
        return array_value(std::move(out));
    }
    // magazines & co. [object, includeEmpty]
    template<value(*Fn)(runtime&, const std::shared_ptr<object>&, bool)>
    value magazines_list_object(runtime& rt, value::cref right) { return Fn(rt, obj_of(right), false); }
    template<value(*Fn)(runtime&, const std::shared_ptr<object>&, bool)>
    value magazines_list_array(runtime& rt, value::cref right)
    {
        auto arr = arr_of(right);
        return Fn(rt, obj_of(elem(arr, 0)), bool_of(elem(arr, 1), false));
    }
    value weapons_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return array_value({}); }
        auto& st = state_of(rt, obj);
        std::vector<std::string> out;
        if (!is_unit(rt, obj))
        {
            for (auto& tw : st.turret_weapons) { out.push_back(tw.cls); }
            return strings_value(out);
        }
        for (auto* w : st.weapons()) { if (!w->empty()) { out.push_back(w->cls); } }
        for (auto& e : st.extra_weapons) { out.push_back(e); }
        return strings_value(out);
    }
    // someAmmo: whether a weapon of the unit/vehicle has ammunition left.
    // A loaded magazine (or a pylon, which brings its own weapon) with ammo
    // counts as it is; a carried unit magazine or a turret magazine counts
    // when one of the weapons takes it. A weapon missing from CfgWeapons
    // has unknown magazines, so then any magazine with ammo is taken to fit.
    value someammo_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return false; }
        auto& st = state_of(rt, obj);
        std::vector<std::string> weapons;
        if (is_unit(rt, obj))
        {
            for (auto* w : st.weapons())
            {
                if (w->empty()) { continue; }
                if ((w->mag && w->mag->ammo > 0) || (w->mag2 && w->mag2->ammo > 0)) { return true; }
                weapons.push_back(w->cls);
            }
            weapons.insert(weapons.end(), st.extra_weapons.begin(), st.extra_weapons.end());
        }
        else
        {
            for (auto& p : st.pylons) { if (!p.mag.cls.empty() && p.mag.ammo > 0) { return true; } }
            for (auto& tw : st.turret_weapons) { weapons.push_back(tw.cls); }
        }
        if (weapons.empty()) { return false; }
        std::vector<std::string> compatible;
        bool any_unknown = false;
        for (auto& w : weapons)
        {
            if (cfg_class(rt, "CfgWeapons", w).empty()) { any_unknown = true; continue; }
            auto mags = vehicle_weapon_magazines(rt, w);
            compatible.insert(compatible.end(), mags.begin(), mags.end());
        }
        auto usable = [&](const magazine_t& m) { return m.ammo > 0 && (any_unknown || contains_lower(compatible, m.cls)); };
        if (is_unit(rt, obj))
        {
            for (auto* ct : st.worn())
            {
                if (ct->empty()) { continue; }
                for (auto& m : ct->cargo->magazines) { if (usable(m)) { return true; } }
            }
            return false;
        }
        for (auto& tm : st.turret_magazines) { if (usable(tm.mag)) { return true; } }
        return false;
    }
    value weaponsitems_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return array_value({}); }
        auto& st = state_of(rt, obj);
        std::vector<value> out;
        if (!is_unit(rt, obj))
        {
            for (auto& tw : st.turret_weapons)
            {
                weapon_t w;
                w.cls = tw.cls;
                if (auto* tm = vehicle_weapon_magazine(rt, st, tw.cls)) { w.mag = tm->mag; }
                out.push_back(weapon_loadout_value(w));
            }
            return array_value(std::move(out));
        }
        for (auto* w : st.weapons()) { if (!w->empty()) { out.push_back(weapon_loadout_value(*w)); } }
        return array_value(std::move(out));
    }
    // map, compass, watch, radio, gps, NVG, then the binocular
    value assigneditems_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return array_value({}); }
        auto& st = state_of(rt, obj);
        std::vector<std::string> out;
        for (auto i : { LNK_MAP, LNK_COMPASS, LNK_WATCH, LNK_RADIO, LNK_GPS, LNK_NVG })
        {
            if (!st.linked[i].empty()) { out.push_back(st.linked[i]); }
        }
        if (!st.binocular.empty()) { out.push_back(st.binocular.cls); }
        return strings_value(out);
    }
    value currentweapon_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return ""; }
        auto& st = state_of(rt, obj);
        if (is_unit(rt, obj)) { return unit_current_weapon(st); }
        for (auto& tw : st.turret_weapons) { if (iequals(tw.cls, st.selected_weapon)) { return tw.cls; } }
        return st.turret_weapons.empty() ? std::string() : st.turret_weapons.front().cls;
    }
    value currentmagazine_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return ""; }
        auto& st = state_of(rt, obj);
        if (is_unit(rt, obj)) { return unit_current_magazine(rt, st); }
        auto weapon = currentweapon_object(rt, right);
        if (auto* tm = vehicle_weapon_magazine(rt, st, str_of(weapon))) { return tm->mag.cls; }
        return st.turret_magazines.empty() ? std::string() : st.turret_magazines.front().mag.cls;
    }
    value currentmuzzle_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return ""; }
        auto& st = state_of(rt, obj);
        if (!is_unit(rt, obj)) { return currentweapon_object(rt, right); }
        auto weapon = unit_current_weapon(st);
        if (auto* w = find_weapon(st, weapon))
        {
            if (!st.selected_muzzle.empty() && iequals(st.selected_weapon, w->cls) && muzzle_index(rt, *w, st.selected_muzzle) == 1) { return st.selected_muzzle; }
        }
        return weapon;
    }
    value needreload_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!is_unit(rt, obj)) { return 0; }
        auto& st = state_of(rt, obj);
        auto* w = find_weapon(st, unit_current_weapon(st));
        if (!w) { return 0; }
        auto& mag = (!st.selected_muzzle.empty() && muzzle_index(rt, *w, st.selected_muzzle) == 1) ? w->mag2 : w->mag;
        return (!mag || mag->ammo <= 0) ? 1 : 0;
    }
    value reload_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (is_unit(rt, obj)) { unit_reload(rt, state_of(rt, obj)); }
        return {};
    }
    value load_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return 0; }
        auto& st = state_of(rt, obj);
        if (!is_unit(rt, obj))
        {
            if (st.cargo->capacity <= 0) { return 0; }
            return cargo_mass(rt, *st.cargo) / st.cargo->capacity;
        }
        return unit_total_mass(rt, st) / max_soldier_load(rt);
    }
    value loadabs_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return 0; }
        auto& st = state_of(rt, obj);
        return is_unit(rt, obj) ? unit_total_mass(rt, st) : cargo_mass(rt, *st.cargo);
    }
    value maxload_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return 0; }
        auto& st = state_of(rt, obj);
        if (is_unit(rt, obj)) { return max_soldier_load(rt); }
        return std::max(0.0f, st.cargo->capacity);
    }
#pragma endregion

#pragma region unit removal
    value removeallweapons_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return {}; }
        auto& st = state_of(rt, obj);
        if (is_unit(rt, obj)) { unit_remove_all_weapons(st); }
        else { st.turret_weapons.clear(); }
        return {};
    }
    value removeallitems_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!is_unit(rt, obj)) { return {}; }
        for (auto* ct : state_of(rt, obj).worn()) { if (!ct->empty()) { cargo_remove_items(*ct->cargo); } }
        return {};
    }
    value removeallitemswithmagazines_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!is_unit(rt, obj)) { return {}; }
        for (auto* ct : state_of(rt, obj).worn())
        {
            if (ct->empty()) { continue; }
            cargo_remove_items(*ct->cargo);
            ct->cargo->magazines.clear();
        }
        return {};
    }
    // The assignedItems: the linked items and the binocular (a weapon),
    // with all_items also headgear and goggles.
    void remove_assigned_items(inv_state& st, bool all_items, bool binocular)
    {
        for (auto& l : st.linked) { l.clear(); }
        if (binocular && !st.binocular.empty())
        {
            if (iequals(st.selected_weapon, st.binocular.cls))
            {
                st.selected_weapon.clear();
                st.selected_muzzle.clear();
                st.selected_mode.clear();
            }
            st.binocular = weapon_t{};
        }
        if (all_items)
        {
            st.headgear.clear();
            st.goggles.clear();
        }
    }
    value removeallassigneditems_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (obj) { remove_assigned_items(state_of(rt, obj), false, true); }
        return {};
    }
    value removeallassigneditems_array(runtime& rt, value::cref right)
    {
        auto arr = arr_of(right);
        auto obj = obj_of(elem(arr, 0));
        if (obj) { remove_assigned_items(state_of(rt, obj), bool_of(elem(arr, 1), false), bool_of(elem(arr, 2), true)); }
        return {};
    }
    value removeallcontainers_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (obj) { for (auto* ct : state_of(rt, obj).worn()) { *ct = container_t{}; } }
        return {};
    }
    value clearallitemsfrombackpack_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return {}; }
        auto& bp = state_of(rt, obj).backpack;
        if (!bp.empty())
        {
            auto capacity = bp.cargo->capacity;
            *bp.cargo = cargo_t{};
            bp.cargo->capacity = capacity;
        }
        return {};
    }
#pragma endregion

#pragma region cargo getters
    cargo_t* cargo_of(runtime& rt, value::cref v)
    {
        auto obj = obj_of(v);
        if (!obj) { return nullptr; }
        return state_of(rt, obj).cargo.get();
    }
    value itemcargo_object(runtime& rt, value::cref right)
    {
        auto c = cargo_of(rt, right);
        return c ? strings_value(cargo_item_list(*c)) : array_value({});
    }
    value magazinecargo_object(runtime& rt, value::cref right)
    {
        auto c = cargo_of(rt, right);
        return c ? strings_value(cargo_magazine_list(*c)) : array_value({});
    }
    value weaponcargo_object(runtime& rt, value::cref right)
    {
        auto c = cargo_of(rt, right);
        return c ? strings_value(cargo_weapon_list(*c)) : array_value({});
    }
    value backpackcargo_object(runtime& rt, value::cref right)
    {
        auto c = cargo_of(rt, right);
        return c ? strings_value(cargo_backpack_list(*c)) : array_value({});
    }
    value magazinesammocargo_object(runtime& rt, value::cref right)
    {
        auto c = cargo_of(rt, right);
        return c ? magazines_ammo_value(c->magazines) : array_value({});
    }
    value weaponsitemscargo_object(runtime& rt, value::cref right)
    {
        auto c = cargo_of(rt, right);
        if (!c) { return array_value({}); }
        std::vector<value> out;
        for (auto& w : c->weapons) { out.push_back(weapon_loadout_value(w)); }
        return array_value(std::move(out));
    }
    value getitemcargo_object(runtime& rt, value::cref right)
    {
        grouped g;
        if (auto c = cargo_of(rt, right))
        {
            for (auto& it : c->items) { g.add(it.first, it.second); }
            for (auto& ct : c->containers) { if (!ct.backpack) { g.add(ct.cls); } }
        }
        return g.to_value();
    }
    value getmagazinecargo_object(runtime& rt, value::cref right)
    {
        grouped g;
        if (auto c = cargo_of(rt, right)) { for (auto& m : c->magazines) { g.add(m.cls); } }
        return g.to_value();
    }
    value getweaponcargo_object(runtime& rt, value::cref right)
    {
        grouped g;
        if (auto c = cargo_of(rt, right)) { for (auto& w : c->weapons) { g.add(w.cls); } }
        return g.to_value();
    }
    value getbackpackcargo_object(runtime& rt, value::cref right)
    {
        grouped g;
        if (auto c = cargo_of(rt, right)) { for (auto& ct : c->containers) { if (ct.backpack) { g.add(ct.cls); } } }
        return g.to_value();
    }
    value everycontainer_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return array_value({}); }
        auto& st = state_of(rt, obj);
        std::vector<value> out;
        if (is_unit(rt, obj))
        {
            for (auto* ct : st.worn())
            {
                if (!ct->empty()) { out.push_back(array_value({ ct->cls, obj_value(container_object(rt, *ct)) })); }
            }
            return array_value(std::move(out));
        }
        for (auto& ct : st.cargo->containers) { out.push_back(array_value({ ct.cls, obj_value(container_object(rt, ct)) })); }
        return array_value(std::move(out));
    }
    value everybackpack_object(runtime& rt, value::cref right)
    {
        // Like firstBackpack and everyContainer, a unit's answer is its worn
        // backpack.
        auto obj = obj_of(right);
        std::vector<value> out;
        if (is_unit(rt, obj))
        {
            auto& st = state_of(rt, obj);
            if (!st.backpack.empty()) { out.push_back(obj_value(container_object(rt, st.backpack))); }
            return array_value(std::move(out));
        }
        auto c = cargo_of(rt, right);
        if (c) { for (auto& ct : c->containers) { if (ct.backpack) { out.push_back(obj_value(container_object(rt, ct))); } } }
        return array_value(std::move(out));
    }
    value firstbackpack_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return obj_value({}); }
        auto& st = state_of(rt, obj);
        if (is_unit(rt, obj)) { return obj_value(container_object(rt, st.backpack)); }
        for (auto& ct : st.cargo->containers) { if (ct.backpack) { return obj_value(container_object(rt, ct)); } }
        return obj_value({});
    }
    value clearitemcargo_object(runtime& rt, value::cref right)
    {
        if (auto c = cargo_of(rt, right)) { cargo_remove_items(*c); }
        return {};
    }
    value clearmagazinecargo_object(runtime& rt, value::cref right)
    {
        if (auto c = cargo_of(rt, right)) { c->magazines.clear(); }
        return {};
    }
    value clearweaponcargo_object(runtime& rt, value::cref right)
    {
        if (auto c = cargo_of(rt, right)) { c->weapons.clear(); }
        return {};
    }
    value clearbackpackcargo_object(runtime& rt, value::cref right)
    {
        if (auto c = cargo_of(rt, right))
        {
            c->containers.erase(std::remove_if(c->containers.begin(), c->containers.end(), [](const auto& ct) { return ct.backpack; }), c->containers.end());
        }
        return {};
    }
#pragma endregion

#pragma region vehicles
    value magazinesallturrets_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return array_value({}); }
        std::vector<value> out;
        for (auto& tm : state_of(rt, obj).turret_magazines)
        {
            out.push_back(array_value({ tm.mag.cls, turret_value(tm.turret), tm.mag.ammo, tm.id, 0 }));
        }
        return array_value(std::move(out));
    }
    value getpylonmagazines_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return array_value({}); }
        std::vector<std::string> out;
        for (auto& p : state_of(rt, obj).pylons) { out.push_back(p.mag.cls); }
        return strings_value(out);
    }
    value getammocargo_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return 0; }
        auto& st = state_of(rt, obj);
        if (st.ammo_cargo) { return *st.ammo_cargo; }
        if (!obj->config().is_null() && cfg_number(rt, obj->config().navigate(rt.confighost()), "transportAmmo").value_or(0) > 0) { return 1; }
        return 0;
    }
    value setammocargo_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (obj) { state_of(rt, obj).ammo_cargo = std::clamp(num_of(right, 0), 0.0f, 1.0f); }
        return {};
    }
    value setvehicleammo_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return {}; }
        auto& st = state_of(rt, obj);
        auto fraction = std::clamp(num_of(right, 1), 0.0f, 1.0f);
        auto scale = [fraction](magazine_t& m) { m.ammo = (int)std::lround(m.capacity * fraction); };
        if (is_unit(rt, obj)) { for (auto* m : unit_all_magazines(st)) { scale(*m); } }
        for (auto& tm : st.turret_magazines) { scale(tm.mag); }
        for (auto& p : st.pylons) { if (!p.mag.cls.empty()) { scale(p.mag); } }
        return {};
    }
    value ammoonpylon_object_any(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return 0; }
        auto& st = state_of(rt, obj);
        auto index = pylon_index(st, right, false);
        if (index < 0) { return 0; }
        return st.pylons[index].mag.ammo;
    }
    value setammoonpylon_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto arr = arr_of(right);
        if (!obj || !arr) { return {}; }
        auto& st = state_of(rt, obj);
        auto index = pylon_index(st, elem(arr, 0), false);
        if (index < 0) { return {}; }
        auto& mag = st.pylons[index].mag;
        if (mag.cls.empty()) { return {}; }
        mag.ammo = std::clamp((int)num_of(elem(arr, 1), 0), 0, mag.capacity);
        return {};
    }
    value setpylonloadout_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto arr = arr_of(right);
        if (!obj || !arr) { return false; }
        auto& st = state_of(rt, obj);
        auto index = pylon_index(st, elem(arr, 0), !st.config_pylons);
        if (index < 0) { return false; }
        auto& pylon = st.pylons[index];
        auto mag = str_of(elem(arr, 1));
        if (mag.empty()) { pylon.mag = magazine_t{}; pylon.mag.capacity = 0; }
        else { pylon.mag = make_magazine(rt, mag); }
        auto turret = elem(arr, 3);
        if (!turret.empty()) { pylon.turret = parse_turret(turret); }
        return true;
    }
    value getcompatiblepylonmagazines_object_any(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return array_value({}); }
        auto& st = state_of(rt, obj);
        auto index = pylon_index(st, right, false);
        if (index >= 0 && !st.pylons[index].hardpoints.empty()) { return compatible_pylon_magazines(rt, st.pylons[index].hardpoints); }
        if (obj->config().is_null()) { return array_value({}); }
        return compatible_pylon_magazines(rt, config_pylon_hardpoints(rt, obj->config().navigate(rt.confighost()), right));
    }
    value getcompatiblepylonmagazines_string_any(runtime& rt, value::cref left, value::cref right)
    {
        auto vehicle = cfg_class(rt, "CfgVehicles", str_of(left));
        if (vehicle.empty()) { return array_value({}); }
        return compatible_pylon_magazines(rt, config_pylon_hardpoints(rt, vehicle, right));
    }
    value addmagazineturret_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto arr = arr_of(right);
        if (!obj || !arr) { return {}; }
        auto cls = str_of(elem(arr, 0));
        if (cls.empty()) { return {}; }
        auto& st = state_of(rt, obj);
        auto ammo = elem(arr, 2);
        st.turret_magazines.push_back({ make_magazine(rt, cls, ammo.empty() ? -1 : (int)num_of(ammo, -1)), parse_turret(elem(arr, 1)), st.next_magazine_id++ });
        return {};
    }
    template<bool All>
    value removemagazinesturret_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto arr = arr_of(right);
        if (!obj || !arr) { return {}; }
        auto cls = str_of(elem(arr, 0));
        auto path = parse_turret(elem(arr, 1));
        auto& mags = state_of(rt, obj).turret_magazines;
        for (auto it = mags.begin(); it != mags.end();)
        {
            if (iequals(it->mag.cls, cls) && it->turret == path)
            {
                it = mags.erase(it);
                if (!All) { break; }
            }
            else { ++it; }
        }
        return {};
    }
    value addweaponturret_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto arr = arr_of(right);
        if (!obj || !arr) { return {}; }
        auto cls = str_of(elem(arr, 0));
        if (cls.empty()) { return {}; }
        state_of(rt, obj).turret_weapons.push_back({ cls, parse_turret(elem(arr, 1)) });
        return {};
    }
    value removeweaponturret_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto arr = arr_of(right);
        if (!obj || !arr) { return {}; }
        auto cls = str_of(elem(arr, 0));
        auto path = parse_turret(elem(arr, 1));
        auto& weapons = state_of(rt, obj).turret_weapons;
        weapons.erase(std::remove_if(weapons.begin(), weapons.end(), [&](const auto& w) { return iequals(w.cls, cls) && w.turret == path; }), weapons.end());
        return {};
    }
    value weaponsturret_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return array_value({}); }
        auto path = parse_turret(right);
        std::vector<std::string> out;
        for (auto& w : state_of(rt, obj).turret_weapons) { if (w.turret == path) { out.push_back(w.cls); } }
        return strings_value(out);
    }
    value magazinesturret_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto arr = arr_of(right);
        if (!obj || !arr) { return array_value({}); }
        // [turretPath] or [turretPath, includeEmpty]
        auto first = elem(arr, 0);
        auto path = first.is<t_array>() ? parse_turret(first) : parse_turret(right);
        auto include_empty = first.is<t_array>() ? bool_of(elem(arr, 1), false) : false;
        std::vector<std::string> out;
        for (auto& tm : state_of(rt, obj).turret_magazines)
        {
            if (tm.turret == path && (include_empty || tm.mag.ammo > 0)) { out.push_back(tm.mag.cls); }
        }
        return strings_value(out);
    }
    value magazineturretammo_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto arr = arr_of(right);
        if (!obj || !arr) { return 0; }
        auto cls = str_of(elem(arr, 0));
        auto path = parse_turret(elem(arr, 1));
        for (auto& tm : state_of(rt, obj).turret_magazines) { if (iequals(tm.mag.cls, cls) && tm.turret == path) { return tm.mag.ammo; } }
        return 0;
    }
    value setmagazineturretammo_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto arr = arr_of(right);
        if (!obj || !arr) { return {}; }
        auto cls = str_of(elem(arr, 0));
        auto ammo = (int)num_of(elem(arr, 1), 0);
        auto path = parse_turret(elem(arr, 2));
        for (auto& tm : state_of(rt, obj).turret_magazines)
        {
            if (iequals(tm.mag.cls, cls) && tm.turret == path) { tm.mag.ammo = std::clamp(ammo, 0, tm.mag.capacity); break; }
        }
        return {};
    }
#pragma endregion

#pragma region compatible magazines
    void push_unique(std::vector<std::string>& out, const std::string& cls)
    {
        if (std::none_of(out.begin(), out.end(), [&](const std::string& s) { return iequals(s, cls); })) { out.push_back(cls); }
    }
    // compatibleMagazines weapon: magazines[] and the CfgMagazineWells
    // entries of magazineWell[] of every muzzle, in that order and without
    // duplicates. compatibleMagazines ammo (Arma 2.22): every CfgMagazines
    // class firing it, none for submunition or missile ammo. Config only.
    value compatiblemagazines_string(runtime& rt, value::cref right)
    {
        auto cls = str_of(right);
        std::vector<std::string> out;
        if (!cfg_class(rt, "CfgWeapons", cls).empty())
        {
            auto muzzles = weapon_muzzles(rt, cls);
            for (size_t i = 0; i < muzzles.size(); i++)
            {
                for (auto& m : muzzle_magazine_classes(rt, cls, i)) { push_unique(out, m); }
            }
            return strings_value(out);
        }
        auto ammo = cfg_class(rt, "CfgAmmo", cls);
        if (ammo.empty()) { return strings_value(out); }
        auto simulation = cfg_text(rt, ammo, "simulation");
        if (iequals(simulation, "shotSubmunitions") || iequals(simulation, "shotMissile")) { return strings_value(out); }
        for (auto& mag : cfg_subclasses(rt, cfg_child(rt, rt.confighost().root(), "CfgMagazines")))
        {
            if (iequals(cfg_text(rt, mag, "ammo"), cls)) { push_unique(out, mag->name); }
        }
        return strings_value(out);
    }
    // compatibleMagazines [weapon, muzzle]: one muzzle; "this" (or the
    // weapon's own name) is the primary one.
    value compatiblemagazines_array(runtime& rt, value::cref right)
    {
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 2>{ t_string(), t_string() })) { return array_value({}); }
        auto weapon = str_of(arr->at(0));
        auto muzzle = str_of(arr->at(1));
        auto muzzles = weapon_muzzles(rt, weapon);
        std::vector<std::string> out;
        for (size_t i = 0; i < muzzles.size(); i++)
        {
            bool primary = iequals(muzzles[i], "this");
            if (iequals(muzzles[i], muzzle) || (primary && (iequals(muzzle, "this") || iequals(muzzle, weapon))))
            {
                for (auto& m : muzzle_magazine_classes(rt, weapon, i)) { push_unique(out, m); }
                break;
            }
        }
        return strings_value(out);
    }
#pragma endregion

#pragma region artillery
    // Artillery
    // =========
    // Which turret magazines are artillery ammunition: a magazine counts
    // when a weapon of its turret loads it (a config weapon lists it in
    // magazines[]/magazineWell[], a weapon the config does not know is taken
    // to load every magazine of its turret) and
    //  - its ammo has artilleryLock in CfgAmmo (what the engine keys on),
    //    when the magazine and its ammo are in the loaded config,
    //  - else that weapon fires artilleryLock ammo (any of its config
    //    magazines does),
    //  - else, with no config to ask, the weapon's or the magazine's class
    //    name follows the artillery naming conventions (vanilla, RHS, CUP).
    //
    // Range: artillery fires high angle (45 degrees up to the turret's
    // maxElev, 80 when unknown) without air friction (artilleryLock forces
    // it off), so a fire mode with muzzle velocity v reaches from
    // v^2 sin(2 maxElev) / g to v^2 / g, measured in 2D (there is no terrain
    // here). v is the magazine's initSpeed (or the weapon's, a negative one
    // scaling the magazine's) times the mode's artilleryCharge, for every
    // entry of the muzzle's modes[]. Without an initSpeed in config the
    // range is a fixed 50 m to 40 km band, which covers every vanilla piece
    // from the mortar to the rocket artillery.
    //
    // A gun fires only while it is alive and crewed (an empty gun cannot
    // fire, as in Arma), and only magazines with rounds left count. Units
    // seated in a vehicle stand for their vehicle.
    constexpr float artillery_gravity = 9.8066f;
    constexpr float artillery_default_min_range = 50.0f;
    constexpr float artillery_default_max_range = 40000.0f;
    constexpr float artillery_default_max_elevation = 80.0f;
    constexpr float artillery_pi = 3.14159265358979f;

    bool artillery_name(const std::string& cls)
    {
        auto n = lower(cls);
        return has_any(n, { "mortar", "howitzer", "artillery", "arty", "mlrs", "_mo_", "230mm",
            "2b14", "2a18", "2a64", "2a65", "d30", "m119", "m252", "m284", "m777", "bm21", "bm-21" });
    }
    // Whether the magazine's ammo has artilleryLock; nothing when the config
    // does not know the magazine or its ammo.
    std::optional<bool> artillery_magazine_config(runtime& rt, const std::string& mag)
    {
        auto m = cfg_class(rt, "CfgMagazines", mag);
        if (m.empty()) { return {}; }
        auto ammo = cfg_class(rt, "CfgAmmo", cfg_text(rt, m, "ammo"));
        if (ammo.empty()) { return {}; }
        return cfg_number(rt, ammo, "artilleryLock").value_or(0) > 0;
    }
    // Whether a config weapon fires artilleryLock ammo; nothing when the
    // config knows none of its magazines.
    std::optional<bool> artillery_weapon_config(runtime& rt, const std::string& weapon)
    {
        std::optional<bool> out;
        for (auto& mag : vehicle_weapon_magazines(rt, weapon))
        {
            auto known = artillery_magazine_config(rt, mag);
            if (!known) { continue; }
            if (*known) { return true; }
            out = false;
        }
        return out;
    }
    struct artillery_magazine
    {
        turret_magazine_t* magazine;
        const turret_weapon_t* weapon;
    };
    // The artillery magazines of a vehicle, each with a weapon of its turret
    // that fires it, in magazine order.
    std::vector<artillery_magazine> artillery_magazines(runtime& rt, inv_state& st)
    {
        std::vector<artillery_magazine> out;
        for (auto& tm : st.turret_magazines)
        {
            auto by_magazine = artillery_magazine_config(rt, tm.mag.cls);
            for (auto& w : st.turret_weapons)
            {
                if (w.turret != tm.turret) { continue; }
                bool known = !cfg_class(rt, "CfgWeapons", w.cls).empty();
                if (known && !contains_lower(vehicle_weapon_magazines(rt, w.cls), tm.mag.cls)) { continue; }
                auto artillery = by_magazine;
                if (!artillery && known) { artillery = artillery_weapon_config(rt, w.cls); }
                if (!artillery) { artillery = artillery_name(w.cls) || artillery_name(tm.mag.cls); }
                if (*artillery) { out.push_back({ &tm, &w }); break; }
            }
        }
        return out;
    }
    std::shared_ptr<object> artillery_piece(const std::shared_ptr<object>& obj)
    {
        if (!obj) { return {}; }
        if (!obj->is_vehicle())
        {
            auto vehicle = obj->parent_object();
            if (vehicle && !vehicle->is_null()) { return vehicle->value(); }
        }
        return obj;
    }
    bool artillery_crewed(const std::shared_ptr<object>& piece)
    {
        if (!piece->is_vehicle()) { return piece->alive(); }
        auto seated = [](const std::shared_ptr<d_object>& d) { return d && !d->is_null() && d->value()->alive(); };
        if (seated(piece->driver()) || seated(piece->gunner()) || seated(piece->commander())) { return true; }
        for (auto& s : piece->soldiers()) { if (seated(s)) { return true; } }
        return false;
    }
    float artillery_max_elevation(runtime& rt, const std::shared_ptr<object>& piece, const turret_path& path)
    {
        if (piece->config().is_null() || path.empty() || path.front() < 0) { return artillery_default_max_elevation; }
        auto turret = piece->config().navigate(rt.confighost());
        for (auto index : path)
        {
            auto turrets = cfg_subclasses(rt, cfg_child(rt, turret, "Turrets"));
            if (index < 0 || (size_t)index >= turrets.size()) { return artillery_default_max_elevation; }
            turret = turrets[(size_t)index];
        }
        return cfg_number(rt, turret, "maxElev").value_or(artillery_default_max_elevation);
    }
    // Muzzle velocities of the fire modes of the weapon's muzzle loading the
    // magazine, slowest first; empty when the config gives no initSpeed.
    std::vector<float> artillery_speeds(runtime& rt, const std::string& weapon, const std::string& mag)
    {
        std::vector<float> out;
        float speed = 0;
        auto m = cfg_class(rt, "CfgMagazines", mag);
        if (!m.empty()) { speed = cfg_number(rt, m, "initSpeed").value_or(0); }
        auto w = cfg_class(rt, "CfgWeapons", weapon);
        auto muzzle = w;
        if (!w.empty())
        {
            auto muzzles = weapon_muzzles(rt, weapon);
            for (size_t i = 0; i < muzzles.size(); i++)
            {
                if (!contains_lower(muzzle_magazines(rt, weapon, i), mag)) { continue; }
                auto found = iequals(muzzles[i], "this") ? w : cfg_child(rt, w, muzzles[i]);
                if (!found.empty()) { muzzle = found; }
                break;
            }
            if (auto own = cfg_number(rt, muzzle, "initSpeed"))
            {
                if (*own > 0) { speed = *own; }
                else if (*own < 0) { speed *= -*own; }
            }
        }
        if (speed <= 0) { return out; }
        std::vector<confignav> modes;
        if (!muzzle.empty())
        {
            for (auto& name : cfg_strings(rt, muzzle, "modes"))
            {
                auto mode = iequals(name, "this") ? muzzle : cfg_child(rt, muzzle, name);
                if (!mode.empty()) { modes.push_back(mode); }
            }
            if (modes.empty()) { modes.push_back(muzzle); }
        }
        if (modes.empty()) { out.push_back(speed); }
        for (auto& mode : modes)
        {
            auto v = speed * cfg_number(rt, mode, "artilleryCharge").value_or(1.0f);
            if (v > 0) { out.push_back(v); }
        }
        std::sort(out.begin(), out.end());
        return out;
    }
    // Muzzle velocity of the slowest fire mode reaching the distance, 0 for
    // the default band; nothing when out of range.
    std::optional<float> artillery_reach(runtime& rt, const std::shared_ptr<object>& piece, const artillery_magazine& am, float distance)
    {
        auto speeds = artillery_speeds(rt, am.weapon->cls, am.magazine->mag.cls);
        if (speeds.empty())
        {
            if (distance >= artillery_default_min_range && distance <= artillery_default_max_range) { return 0.0f; }
            return {};
        }
        auto elevation = std::clamp(artillery_max_elevation(rt, piece, am.weapon->turret), 45.0f, 89.9f);
        auto low = std::sin(2.0f * elevation * artillery_pi / 180.0f);
        for (auto v : speeds)
        {
            auto max = v * v / artillery_gravity;
            if (distance >= max * low && distance <= max) { return v; }
        }
        return {};
    }
    // Time of flight of the high angle shot; the default band uses the
    // velocity whose maximum range is the band's.
    float artillery_eta(float speed, float distance)
    {
        auto v = speed > 0 ? speed : std::sqrt(artillery_gravity * artillery_default_max_range);
        auto s = std::clamp(artillery_gravity * distance / (v * v), 0.0f, 1.0f);
        auto angle = (artillery_pi - std::asin(s)) / 2.0f;
        return 2.0f * v * std::sin(angle) / artillery_gravity;
    }
    struct artillery_shot
    {
        artillery_magazine round;
        float speed;
        float distance;
    };
    // How the piece fires the magazine (exact class name, as in Arma) at the
    // target: the first artillery magazine of that class with rounds left
    // whose weapon reaches; nothing when it cannot.
    std::optional<artillery_shot> artillery_solution(runtime& rt, const std::shared_ptr<object>& piece, const std::string& mag, const std::array<float, 2>& target)
    {
        if (!piece || !piece->alive() || !artillery_crewed(piece)) { return {}; }
        auto position = piece->position();
        auto distance = std::hypot(target[0] - position.x, target[1] - position.y);
        for (auto& am : artillery_magazines(rt, state_of(rt, piece)))
        {
            if (am.magazine->mag.cls != mag || am.magazine->mag.ammo <= 0) { continue; }
            if (auto speed = artillery_reach(rt, piece, am, distance)) { return artillery_shot{ am, *speed, distance }; }
        }
        return {};
    }
    std::optional<std::array<float, 2>> artillery_target(runtime& rt, value::cref v)
    {
        auto arr = arr_of(v);
        if (!arr || !arr->check_type(rt, t_scalar(), 2, 3)) { return {}; }
        return std::array<float, 2>{ num_of(arr->at(0), 0), num_of(arr->at(1), 0) };
    }
    value getartilleryammo_array(runtime& rt, value::cref right)
    {
        std::vector<std::string> out;
        for (auto& e : *right.data<d_array>())
        {
            auto piece = artillery_piece(obj_of(e));
            if (!piece) { continue; }
            for (auto& am : artillery_magazines(rt, state_of(rt, piece)))
            {
                if (am.magazine->mag.ammo > 0) { push_unique(out, am.magazine->mag.cls); }
            }
        }
        return strings_value(out);
    }
    // pos inRangeOfArtillery [units, magazine]: true when every unit can
    // fire the magazine at pos (so for an empty list too).
    value inrangeofartillery_array_array(runtime& rt, value::cref left, value::cref right)
    {
        auto target = artillery_target(rt, left);
        auto arr = right.data<d_array>();
        if (!target || !arr->check_type(rt, std::array<type, 2>{ t_array(), t_string() })) { return false; }
        auto mag = str_of(arr->at(1));
        for (auto& e : *arr->at(0).data<d_array>())
        {
            if (!artillery_solution(rt, artillery_piece(obj_of(e)), mag, *target)) { return false; }
        }
        return true;
    }
    // unit doArtilleryFire [pos, magazine, rounds]: the burst is fired at
    // once from the first magazine of that class able to reach - at most
    // what is left in it, a mission ends when the gun has to reload, as in
    // Arma - and a rounds count below 1 still fires one round. The gun
    // selects the firing weapon (currentWeapon, weaponState). Nothing
    // happens when the gun cannot reach, has no such rounds or no crew.
    value doartilleryfire_any_array(runtime& rt, value::cref left, value::cref right)
    {
        std::shared_ptr<object> obj;
        if (auto units = arr_of(left)) { obj = obj_of(elem(units, 0)); }
        else { obj = obj_of(left); }
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 3>{ t_array(), t_string(), t_scalar() })) { return {}; }
        auto target = artillery_target(rt, arr->at(0));
        if (!target) { return {}; }
        auto piece = artillery_piece(obj);
        auto shot = artillery_solution(rt, piece, str_of(arr->at(1)), *target);
        if (!shot) { return {}; }
        auto rounds = std::max(1, (int)num_of(arr->at(2), 1));
        auto& mag = shot->round.magazine->mag;
        mag.ammo -= std::min(rounds, mag.ammo);
        auto& st = state_of(rt, piece);
        st.selected_weapon = shot->round.weapon->cls;
        st.selected_mode.clear();
        return {};
    }
    // unit getArtilleryETA [pos, magazine]: flight time of the high angle
    // shot of the slowest fire mode reaching pos, -1 when the unit cannot
    // fire the magazine there.
    value getartilleryeta_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 2>{ t_array(), t_string() })) { return -1; }
        auto target = artillery_target(rt, arr->at(0));
        if (!target) { return -1; }
        auto shot = artillery_solution(rt, artillery_piece(obj_of(left)), str_of(arr->at(1)), *target);
        if (!shot) { return -1; }
        return artillery_eta(shot->speed, shot->distance);
    }
#pragma endregion

#pragma region unit setters
    value addweapon_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto cls = str_of(right);
        if (!obj || cls.empty()) { return {}; }
        auto& st = state_of(rt, obj);
        if (is_unit(rt, obj)) { unit_add_weapon(rt, st, cls); }
        else { st.turret_weapons.push_back({ cls, { -1 } }); }
        return {};
    }
    value removeweapon_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto cls = str_of(right);
        if (!obj || cls.empty()) { return {}; }
        auto& st = state_of(rt, obj);
        if (is_unit(rt, obj)) { unit_remove_weapon(st, cls); }
        else
        {
            auto it = std::find_if(st.turret_weapons.begin(), st.turret_weapons.end(), [&](const auto& w) { return iequals(w.cls, cls); });
            if (it != st.turret_weapons.end()) { st.turret_weapons.erase(it); }
        }
        return {};
    }
    void add_magazine(runtime& rt, const std::shared_ptr<object>& obj, const std::string& cls, int ammo)
    {
        if (!obj || cls.empty()) { return; }
        // Arma only adds magazines here - a class config knows to be
        // something else (an item, a weapon) is not added.
        if (auto k = classify_config(rt, cls); k && *k != kind::magazine) { return; }
        auto& st = state_of(rt, obj);
        if (is_unit(rt, obj)) { unit_add_magazine(rt, st, make_magazine(rt, cls, ammo)); }
        else { st.turret_magazines.push_back({ make_magazine(rt, cls, ammo), { -1 }, st.next_magazine_id++ }); }
    }
    value addmagazine_object_string(runtime& rt, value::cref left, value::cref right)
    {
        add_magazine(rt, obj_of(left), str_of(right), -1);
        return {};
    }
    value addmagazine_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto arr = arr_of(right);
        auto ammo = elem(arr, 1);
        add_magazine(rt, obj_of(left), str_of(elem(arr, 0)), ammo.empty() ? -1 : (int)num_of(ammo, -1));
        return {};
    }
    value addmagazines_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto arr = arr_of(right);
        auto obj = obj_of(left);
        auto cls = str_of(elem(arr, 0));
        auto count = (int)num_of(elem(arr, 1), 1);
        for (int i = 0; i < count; i++) { add_magazine(rt, obj, cls, -1); }
        return {};
    }
    void remove_magazine(runtime& rt, const std::shared_ptr<object>& obj, const std::string& cls, std::optional<int> ammo, bool all)
    {
        if (!obj || cls.empty()) { return; }
        auto& st = state_of(rt, obj);
        if (is_unit(rt, obj))
        {
            while (unit_remove_magazine(st, cls, ammo) && all) {}
            return;
        }
        auto& mags = st.turret_magazines;
        for (auto it = mags.begin(); it != mags.end();)
        {
            if (iequals(it->mag.cls, cls) && (!ammo || it->mag.ammo == *ammo))
            {
                it = mags.erase(it);
                if (!all) { break; }
            }
            else { ++it; }
        }
    }
    value removemagazine_object_string(runtime& rt, value::cref left, value::cref right)
    {
        remove_magazine(rt, obj_of(left), str_of(right), std::nullopt, false);
        return {};
    }
    value removemagazine_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto arr = arr_of(right);
        auto ammo = elem(arr, 1);
        remove_magazine(rt, obj_of(left), str_of(elem(arr, 0)), ammo.empty() ? std::nullopt : std::optional<int>((int)num_of(ammo, 0)), false);
        return {};
    }
    value removemagazines_object_string(runtime& rt, value::cref left, value::cref right)
    {
        remove_magazine(rt, obj_of(left), str_of(right), std::nullopt, true);
        return {};
    }
    value additem_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (is_unit(rt, obj)) { unit_add_anywhere(rt, state_of(rt, obj), str_of(right)); }
        return {};
    }
    value removeitem_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto cls = str_of(right);
        if (!is_unit(rt, obj) || cls.empty()) { return {}; }
        auto& st = state_of(rt, obj);
        for (auto* ct : st.worn())
        {
            if (!ct->empty() && cargo_remove_one(*ct->cargo, cls)) { return {}; }
        }
        // nothing stored: an assigned one goes instead
        for (auto& l : st.linked) { if (iequals(l, cls)) { l.clear(); return {}; } }
        return {};
    }
    value removeitems_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto cls = str_of(right);
        if (!is_unit(rt, obj) || cls.empty()) { return {}; }
        for (auto* ct : state_of(rt, obj).worn()) { if (!ct->empty()) { cargo_remove_all(*ct->cargo, cls); } }
        return {};
    }
    template<container_t inv_state::* Slot>
    value additemto_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return {}; }
        auto& ct = state_of(rt, obj).*Slot;
        if (!ct.empty()) { cargo_add(rt, *ct.cargo, str_of(right), 1, true); }
        return {};
    }
    template<container_t inv_state::* Slot>
    value removeitemfrom_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return {}; }
        auto& ct = state_of(rt, obj).*Slot;
        if (!ct.empty()) { cargo_remove_one(*ct.cargo, str_of(right)); }
        return {};
    }
    // canAddItemToUniform & co: "item" or [item, count]
    std::pair<std::string, int> item_and_count(value::cref v)
    {
        if (auto arr = arr_of(v)) { return { str_of(elem(arr, 0)), (int)num_of(elem(arr, 1), 1) }; }
        return { str_of(v), 1 };
    }
    template<container_t inv_state::* Slot>
    value canaddto_object_any(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return false; }
        auto [cls, count] = item_and_count(right);
        auto& ct = state_of(rt, obj).*Slot;
        if (ct.empty() || cls.empty()) { return false; }
        return cargo_fits(rt, *ct.cargo, class_mass(rt, cls) * (float)std::max(count, 0));
    }
    value canadd_object_any(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return false; }
        auto [cls, count] = item_and_count(right);
        if (cls.empty()) { return false; }
        auto mass = class_mass(rt, cls) * (float)std::max(count, 0);
        auto& st = state_of(rt, obj);
        if (!is_unit(rt, obj)) { return cargo_fits(rt, *st.cargo, mass); }
        for (auto* ct : st.worn()) { if (!ct->empty() && cargo_fits(rt, *ct->cargo, mass)) { return true; } }
        return false;
    }
    template<kind K>
    value wear_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto cls = str_of(right);
        if (!is_unit(rt, obj) || cls.empty()) { return {}; }
        // Arma does not put a class into a slot it does not fit (a vest via
        // forceAddUniform, ...). Only config can tell for sure - names are
        // not trusted enough to refuse a class.
        if (auto k = classify_config(rt, cls); k && *k != K) { return {}; }
        unit_wear(rt, state_of(rt, obj), K, cls);
        return {};
    }
    value linkitem_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (is_unit(rt, obj)) { unit_link(rt, state_of(rt, obj), str_of(right)); }
        return {};
    }
    // Clears the slot holding cls; returns whether anything was found.
    bool unit_unlink(inv_state& st, const std::string& cls)
    {
        if (cls.empty()) { return false; }
        for (auto& l : st.linked) { if (iequals(l, cls)) { l.clear(); return true; } }
        if (iequals(st.headgear, cls)) { st.headgear.clear(); return true; }
        if (iequals(st.goggles, cls)) { st.goggles.clear(); return true; }
        if (!st.binocular.empty() && iequals(st.binocular.cls, cls)) { st.binocular = weapon_t{}; return true; }
        return false;
    }
    value unlinkitem_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (is_unit(rt, obj)) { unit_unlink(state_of(rt, obj), str_of(right)); }
        return {};
    }
    value assignitem_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto cls = str_of(right);
        if (!is_unit(rt, obj) || cls.empty()) { return {}; }
        auto& st = state_of(rt, obj);
        for (auto* ct : st.worn())
        {
            if (ct->empty()) { continue; }
            auto& items = ct->cargo->items;
            auto it = std::find_if(items.begin(), items.end(), [&](const auto& p) { return iequals(p.first, cls); });
            if (it == items.end()) { continue; }
            auto stored = it->first;
            if (--it->second <= 0) { items.erase(it); }
            unit_link(rt, st, stored);
            return {};
        }
        return {};
    }
    value unassignitem_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto cls = str_of(right);
        if (!is_unit(rt, obj) || cls.empty()) { return {}; }
        auto& st = state_of(rt, obj);
        std::string stored;
        for (auto& l : st.linked) { if (iequals(l, cls)) { stored = l; break; } }
        if (stored.empty()) { return {}; }
        unit_unlink(st, stored);
        // back into the inventory, if there is room for it
        for (auto* ct : st.worn())
        {
            if (!ct->empty() && cargo_fits(rt, *ct->cargo, class_mass(rt, stored)))
            {
                cargo_add_routed(rt, *ct->cargo, stored, 1, route::item);
                break;
            }
        }
        return {};
    }
    template<weapon_t inv_state::* Slot, kind K>
    value addslotitem_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!is_unit(rt, obj)) { return {}; }
        weapon_add_item(rt, state_of(rt, obj).*Slot, K, str_of(right));
        return {};
    }
    template<weapon_t inv_state::* Slot>
    value removeslotitem_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!is_unit(rt, obj)) { return {}; }
        weapon_remove_item(state_of(rt, obj).*Slot, str_of(right));
        return {};
    }
    // [weapon, item, instant] or [weapon, [magazine, ammo, muzzle], instant]
    value addweaponitem_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto arr = arr_of(right);
        if (!is_unit(rt, obj) || !arr) { return {}; }
        auto& st = state_of(rt, obj);
        auto* w = find_weapon(st, str_of(elem(arr, 0)));
        if (!w) { return {}; }
        auto item = elem(arr, 1);
        if (auto mag = arr_of(item))
        {
            auto cls = str_of(elem(mag, 0));
            auto ammo = elem(mag, 1);
            auto muzzle = elem(mag, 2);
            int muzzle_i = -1;
            if (!muzzle.empty())
            {
                auto name = str_of(muzzle);
                muzzle_i = (iequals(name, "this") || iequals(name, w->cls)) ? 0 : 1;
            }
            if (cls.empty()) { return {}; }
            // an explicit magazine entry is always loaded, whatever its name
            auto slot = muzzle_i >= 0 ? (muzzle_i == 0 ? wslot::mag : wslot::mag2) : magazine_muzzle(rt, *w, slot_kind_of(st, w), cls);
            auto loaded = make_magazine(rt, cls, ammo.empty() ? -1 : (int)num_of(ammo, -1));
            if (slot == wslot::mag2) { w->mag2 = loaded; }
            else { w->mag = loaded; }
            return {};
        }
        weapon_add_item(rt, *w, slot_kind_of(st, w), str_of(item));
        return {};
    }
    value weaponaccessories_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        if (!obj) { return array_value({}); }
        auto& st = state_of(rt, obj);
        if (auto* w = find_weapon(st, str_of(right))) { return weapon_items4(*w); }
        return array_value({ "", "", "", "" });
    }
    value selectweapon_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto muzzle = str_of(right);
        if (!obj || muzzle.empty()) { return {}; }
        auto& st = state_of(rt, obj);
        st.selected_mode.clear();
        if (!is_unit(rt, obj))
        {
            for (auto& tw : st.turret_weapons) { if (iequals(tw.cls, muzzle)) { st.selected_weapon = tw.cls; break; } }
            return {};
        }
        if (auto* w = find_weapon(st, muzzle))
        {
            st.selected_weapon = w->cls;
            st.selected_muzzle.clear();
            return {};
        }
        for (const auto& e : st.extra_weapons)
        {
            if (iequals(e, muzzle)) { st.selected_weapon = e; st.selected_muzzle.clear(); return {}; }
        }
        // a second muzzle (grenade launcher) name
        for (auto* w : st.weapons())
        {
            if (muzzle_index(rt, *w, muzzle) == 1) { st.selected_weapon = w->cls; st.selected_muzzle = muzzle; return {}; }
        }
        return {};
    }
    value selectweapon_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto arr = arr_of(right);
        auto obj = obj_of(left);
        if (!obj || !arr) { return {}; }
        selectweapon_object_string(rt, left, elem(arr, 0));
        auto muzzle = str_of(elem(arr, 1));
        auto& st = state_of(rt, obj);
        if (auto* w = find_weapon(st, str_of(elem(arr, 0))))
        {
            if (!muzzle.empty() && muzzle_index(rt, *w, muzzle) == 1) { st.selected_muzzle = muzzle; }
        }
        st.selected_mode = str_of(elem(arr, 2));
        return {};
    }
    // weaponState: [weapon, muzzle, firemode, magazine, ammoCount,
    // roundReloadPhase, magazineReloadPhase] of the selected (or given)
    // weapon. Nothing ever reloads here, so both phases are 0, except that
    // roundReloadPhase is -1 when the muzzle has no magazine, as in Arma.
    // The fire mode is the one selectWeapon [weapon, muzzle, mode] chose,
    // else the muzzle's first config modes[] entry ("this" meaning the
    // muzzle itself), else "Single" for classes without config.
    value empty_weapon_state() { return array_value({ "", "", "", "", 0, 0, 0 }); }
    value weapon_state_value(const std::string& weapon, const std::string& muzzle, const std::string& mode, const magazine_t* mag)
    {
        return array_value({ weapon, muzzle, mode, mag ? mag->cls : std::string(), mag ? mag->ammo : 0, mag ? 0 : -1, 0 });
    }
    std::string default_fire_mode(runtime& rt, const std::string& weapon, const std::string& muzzle)
    {
        auto w = cfg_class(rt, "CfgWeapons", weapon);
        if (w.empty()) { return "Single"; }
        auto m = iequals(weapon, muzzle) ? w : cfg_child(rt, w, muzzle);
        if (m.empty()) { return muzzle; }
        auto modes = cfg_strings(rt, m, "modes");
        if (modes.empty() || iequals(modes.front(), "this")) { return muzzle; }
        return modes.front();
    }
    std::string fire_mode(runtime& rt, inv_state& st, const std::string& weapon, const std::string& muzzle)
    {
        auto selected_muzzle = st.selected_muzzle.empty() ? st.selected_weapon : st.selected_muzzle;
        if (!st.selected_mode.empty() && iequals(st.selected_weapon, weapon) && iequals(selected_muzzle, muzzle)) { return st.selected_mode; }
        return default_fire_mode(rt, weapon, muzzle);
    }
    // Unit: the current weapon, or the weapon (searched first) or muzzle
    // given. A weapon whose second muzzle is selected reports that muzzle.
    value unit_weapon_state(runtime& rt, inv_state& st, const std::string& weapon_or_muzzle)
    {
        auto name = weapon_or_muzzle.empty() ? unit_current_weapon(st) : weapon_or_muzzle;
        if (name.empty()) { return empty_weapon_state(); }
        if (auto* w = find_weapon(st, name))
        {
            bool second = !st.selected_muzzle.empty() && iequals(st.selected_weapon, w->cls) && muzzle_index(rt, *w, st.selected_muzzle) == 1;
            auto muzzle = second ? st.selected_muzzle : w->cls;
            auto& mag = second ? w->mag2 : w->mag;
            return weapon_state_value(w->cls, muzzle, fire_mode(rt, st, w->cls, muzzle), mag ? &*mag : nullptr);
        }
        for (const auto& e : st.extra_weapons)
        {
            // Throw/Put: their muzzles are config classes this model does not track
            if (iequals(e, name)) { return weapon_state_value(e, e, fire_mode(rt, st, e, e), nullptr); }
        }
        for (auto* w : st.weapons())
        {
            if (muzzle_index(rt, *w, name) == 1)
            {
                auto muzzles = weapon_muzzles(rt, w->cls);
                auto muzzle = muzzle_name(w->cls, muzzles, 1);
                return weapon_state_value(w->cls, muzzle, fire_mode(rt, st, w->cls, muzzle), w->mag2 ? &*w->mag2 : nullptr);
            }
        }
        return empty_weapon_state();
    }
    // Vehicle: a turret weapon of the given turret (the selected one, else
    // the turret's first, as currentWeapon does) and its first compatible
    // magazine on that turret - any magazine of the turret when the weapon
    // has no config to tell compatibility.
    value vehicle_weapon_state(runtime& rt, inv_state& st, std::optional<turret_path> turret, const std::string& weapon, const std::string& muzzle_arg, const std::string& mode_arg)
    {
        const turret_weapon_t* tw = nullptr;
        auto on_turret = [&](const turret_weapon_t& t) { return !turret || t.turret == *turret; };
        for (auto& t : st.turret_weapons)
        {
            if (!on_turret(t)) { continue; }
            if (!weapon.empty() ? iequals(t.cls, weapon) : iequals(t.cls, st.selected_weapon)) { tw = &t; break; }
        }
        if (!tw && weapon.empty())
        {
            for (auto& t : st.turret_weapons) { if (on_turret(t)) { tw = &t; break; } }
        }
        if (!tw) { return empty_weapon_state(); }
        auto muzzle = muzzle_arg.empty() ? muzzle_name(tw->cls, weapon_muzzles(rt, tw->cls), 0) : muzzle_arg;
        auto compatible = vehicle_weapon_magazines(rt, tw->cls);
        const magazine_t* mag = nullptr;
        for (auto& tm : st.turret_magazines)
        {
            if (tm.turret != tw->turret) { continue; }
            if (compatible.empty() || contains_lower(compatible, tm.mag.cls)) { mag = &tm.mag; break; }
        }
        auto mode = !mode_arg.empty() ? mode_arg
            : (iequals(st.selected_weapon, tw->cls) && !st.selected_mode.empty()) ? st.selected_mode
            : default_fire_mode(rt, tw->cls, muzzle);
        return weapon_state_value(tw->cls, muzzle, mode, mag);
    }
    value weaponstate_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!obj) { return empty_weapon_state(); }
        auto& st = state_of(rt, obj);
        if (is_unit(rt, obj)) { return unit_weapon_state(rt, st, ""); }
        return vehicle_weapon_state(rt, st, std::nullopt, "", "", "");
    }
    value weaponstate_array(runtime& rt, value::cref right)
    {
        auto arr = right.data<d_array>();
        if (!arr->check_type(rt, std::array<type, 5>{ t_object(), t_array(), t_string(), t_string(), t_string() }, 2)) { return empty_weapon_state(); }
        auto obj = obj_of(arr->at(0));
        if (!obj) { return empty_weapon_state(); }
        auto weapon = arr->size() > 2 ? str_of(arr->at(2)) : std::string();
        auto muzzle = arr->size() > 3 ? str_of(arr->at(3)) : std::string();
        auto mode = arr->size() > 4 ? str_of(arr->at(4)) : std::string();
        auto& st = state_of(rt, obj);
        if (is_unit(rt, obj)) { return unit_weapon_state(rt, st, weapon.empty() ? muzzle : weapon); }
        return vehicle_weapon_state(rt, st, parse_turret(arr->at(1)), weapon, muzzle, mode);
    }
    value weaponstate_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto name = str_of(right);
        if (!obj || name.empty()) { return empty_weapon_state(); }
        auto& st = state_of(rt, obj);
        if (is_unit(rt, obj)) { return unit_weapon_state(rt, st, name); }
        return vehicle_weapon_state(rt, st, std::nullopt, name, "", "");
    }
    value ammo_object_string(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto muzzle = str_of(right);
        if (!obj || muzzle.empty()) { return 0; }
        auto& st = state_of(rt, obj);
        if (is_unit(rt, obj))
        {
            auto* mag = unit_muzzle_magazine(rt, st, muzzle);
            return (mag && *mag) ? (*mag)->ammo : 0;
        }
        auto* tm = vehicle_weapon_magazine(rt, st, muzzle);
        return tm ? tm->mag.ammo : 0;
    }
    value setammo_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto arr = arr_of(right);
        if (!obj || !arr) { return {}; }
        auto muzzle = str_of(elem(arr, 0));
        auto count = (int)num_of(elem(arr, 1), 0);
        auto& st = state_of(rt, obj);
        if (is_unit(rt, obj))
        {
            auto* mag = unit_muzzle_magazine(rt, st, muzzle);
            if (mag && *mag) { (*mag)->ammo = std::clamp(count, 0, (*mag)->capacity); }
            return {};
        }
        if (auto* tm = vehicle_weapon_magazine(rt, st, muzzle)) { tm->mag.ammo = std::clamp(count, 0, tm->mag.capacity); }
        return {};
    }
#pragma endregion

#pragma region cargo setters
    std::pair<std::string, int> cargo_args(value::cref right)
    {
        auto arr = arr_of(right);
        // fractional counts (eg. 1 + random 2) are truncated like Arma does
        return { str_of(elem(arr, 0)), (int)std::floor(num_of(elem(arr, 1), 1)) };
    }
    value additemcargo_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto c = cargo_of(rt, left);
        auto [cls, count] = cargo_args(right);
        if (c) { cargo_add(rt, *c, cls, count, false); }
        return {};
    }
    template<route R>
    value addroutedcargo_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto c = cargo_of(rt, left);
        auto [cls, count] = cargo_args(right);
        if (c) { cargo_add_routed(rt, *c, cls, count, R); }
        return {};
    }
    value addmagazineammocargo_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto c = cargo_of(rt, left);
        auto arr = arr_of(right);
        if (!c || !arr) { return {}; }
        auto ammo = elem(arr, 2);
        cargo_add_routed(rt, *c, str_of(elem(arr, 0)), (int)std::floor(num_of(elem(arr, 1), 1)), route::magazine, ammo.empty() ? -1 : (int)num_of(ammo, -1));
        return {};
    }
    value addweaponwithattachmentscargo_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto c = cargo_of(rt, left);
        auto arr = arr_of(right);
        if (!c || !arr) { return {}; }
        auto w = parse_weapon(rt, elem(arr, 0));
        auto count = (int)std::floor(num_of(elem(arr, 1), 1));
        if (w) { for (int i = 0; i < count; i++) { c->weapons.push_back(*w); } }
        return {};
    }
    value setmaxload_object_scalar(runtime& rt, value::cref left, value::cref right)
    {
        auto c = cargo_of(rt, left);
        if (!c) { return false; }
        c->capacity = std::max(0.0f, num_of(right, 0));
        return true;
    }
    value getcontainermaxload_string(runtime& rt, value::cref right)
    {
        auto cls = str_of(right);
        auto k = classify(rt, cls);
        auto capacity = container_capacity(rt, cls, k && *k == kind::backpack);
        return std::max(0.0f, capacity);
    }
#pragma endregion

#pragma region loadouts
    value getunitloadout_object(runtime& rt, value::cref right)
    {
        auto obj = obj_of(right);
        if (!is_unit(rt, obj)) { return array_value({}); }
        return unit_loadout_value(state_of(rt, obj), false);
    }
    value getunitloadout_array(runtime& rt, value::cref right)
    {
        // [unit, fullMagazines]
        auto arr = arr_of(right);
        auto obj = obj_of(elem(arr, 0));
        if (!is_unit(rt, obj)) { return array_value({}); }
        return unit_loadout_value(state_of(rt, obj), bool_of(elem(arr, 1), false));
    }
    value loadout_from_config(runtime& rt, confignav unit)
    {
        if (unit.empty()) { return array_value({}); }
        inv_state st;
        init_unit_from_config(rt, st, unit);
        return unit_loadout_value(st, false);
    }
    value getunitloadout_string(runtime& rt, value::cref right)
    {
        return loadout_from_config(rt, cfg_class(rt, "CfgVehicles", str_of(right)));
    }
    value getunitloadout_config(runtime& rt, value::cref right)
    {
        auto conf = right.data<d_config>()->value();
        if (conf.is_null()) { return array_value({}); }
        return loadout_from_config(rt, conf.navigate(rt.confighost()));
    }
    value setunitloadout_object_array(runtime& rt, value::cref left, value::cref right)
    {
        auto obj = obj_of(left);
        auto arr = arr_of(right);
        if (!is_unit(rt, obj) || !arr) { return {}; }
        auto& st = state_of(rt, obj);
        // [loadout, fullMagazines] form
        if (arr->size() == 2 && elem(arr, 0).is<t_array>() && elem(arr, 1).is<t_boolean>())
        {
            unit_set_loadout(rt, st, arr_of(elem(arr, 0)), bool_of(elem(arr, 1), false));
            return {};
        }
        unit_set_loadout(rt, st, arr, false);
        return {};
    }
    void set_loadout_from_config(runtime& rt, const std::shared_ptr<object>& obj, confignav unit)
    {
        if (!is_unit(rt, obj) || unit.empty()) { return; }
        auto& st = state_of(rt, obj);
        inv_state fresh;
        init_unit_from_config(rt, fresh, unit);
        st.primary = fresh.primary;
        st.secondary = fresh.secondary;
        st.handgun = fresh.handgun;
        st.binocular = fresh.binocular;
        st.extra_weapons = fresh.extra_weapons;
        st.uniform = fresh.uniform;
        st.vest = fresh.vest;
        st.backpack = fresh.backpack;
        st.headgear = fresh.headgear;
        st.goggles = fresh.goggles;
        st.linked = fresh.linked;
    }
    value setunitloadout_object_string(runtime& rt, value::cref left, value::cref right)
    {
        set_loadout_from_config(rt, obj_of(left), cfg_class(rt, "CfgVehicles", str_of(right)));
        return {};
    }
    value setunitloadout_object_config(runtime& rt, value::cref left, value::cref right)
    {
        auto conf = right.data<d_config>()->value();
        if (!conf.is_null()) { set_loadout_from_config(rt, obj_of(left), conf.navigate(rt.confighost())); }
        return {};
    }
#pragma endregion
}

void sqf::operators::inventory::object_deleted(::sqf::runtime::runtime& runtime, const sqf::types::object& obj)
{
    auto& storage = runtime.storage<inventory_storage>();
    auto it = storage.states.find(obj.netid());
    if (it == storage.states.end()) { return; }
    auto state = it->second.state;
    // A container object stands for a container its owner still has.
    if (state->container_handle) { return; }
    // In Arma the unit's uniform, vest and backpack (and the containers in
    // a crate's cargo) are deleted with it.
    storage.states.erase(it);
    for (auto* ct : state->worn()) { drop_container_object(storage, *ct); }
    if (state->cargo) { drop_container_objects(storage, *state->cargo); }
}

void sqf::operators::ops_inventory(::sqf::runtime::runtime& runtime)
{
    using namespace sqf::runtime::sqfop;
    const std::string cfg_note = " Slots/kinds come from CfgWeapons/CfgMagazines/CfgGlasses/CfgVehicles when the class is in the loaded config, otherwise from Arma's naming conventions.";

    // Weapon slots
    runtime.register_sqfop(unary("primaryWeapon", t_object(), "Returns the class name of the unit's primary weapon, or \"\" if it has none.", slot_weapon<&inv_state::primary>));
    runtime.register_sqfop(unary("secondaryWeapon", t_object(), "Returns the class name of the unit's secondary weapon (launcher), or \"\" if it has none.", slot_weapon<&inv_state::secondary>));
    runtime.register_sqfop(unary("handgunWeapon", t_object(), "Returns the class name of the unit's handgun, or \"\" if it has none.", slot_weapon<&inv_state::handgun>));
    runtime.register_sqfop(unary("binocular", t_object(), "Returns the class name of the unit's binocular (Binocular, Rangefinder, Laserdesignator, ...), or \"\" if it has none.", slot_weapon<&inv_state::binocular>));
    runtime.register_sqfop(unary("primaryWeaponItems", t_object(), "Returns [muzzle, pointer, optic, bipod] of the unit's primary weapon (\"\" for empty attachment slots).", slot_items<&inv_state::primary>));
    runtime.register_sqfop(unary("secondaryWeaponItems", t_object(), "Returns [muzzle, pointer, optic, bipod] of the unit's secondary weapon.", slot_items<&inv_state::secondary>));
    runtime.register_sqfop(unary("handgunItems", t_object(), "Returns [muzzle, pointer, optic, bipod] of the unit's handgun.", slot_items<&inv_state::handgun>));
    runtime.register_sqfop(unary("binocularItems", t_object(), "Returns [muzzle, pointer, optic, bipod] of the unit's binocular.", slot_items<&inv_state::binocular>));
    runtime.register_sqfop(unary("primaryWeaponMagazine", t_object(), "Returns the class names of the magazines loaded in the unit's primary weapon (rifle muzzle first, then the grenade launcher muzzle).", slot_magazines<&inv_state::primary>));
    runtime.register_sqfop(unary("secondaryWeaponMagazine", t_object(), "Returns the class names of the magazines loaded in the unit's secondary weapon.", slot_magazines<&inv_state::secondary>));
    runtime.register_sqfop(unary("handgunMagazine", t_object(), "Returns the class names of the magazines loaded in the unit's handgun.", slot_magazines<&inv_state::handgun>));
    runtime.register_sqfop(unary("binocularMagazine", t_object(), "Returns the class names of the magazines loaded in the unit's binocular (eg. Laserbatteries).", slot_magazines<&inv_state::binocular>));
    runtime.register_sqfop(binary(4, "addWeapon", t_object(), t_string(), "Adds a weapon to a unit, replacing whatever was in its slot (primary, secondary, handgun or binocular), or adds a weapon to a vehicle's driver turret. Weapon presets get their LinkedItems attachments and, like in Arma, the weapon is loaded from a compatible magazine in the unit's inventory - which magazines fit is only known from config, so without one nothing is loaded automatically. Linked items (eg. ItemMap) are linked into their slot." + cfg_note, addweapon_object_string));
    runtime.register_sqfop(binary(4, "addWeaponGlobal", t_object(), t_string(), "Same as addWeapon - there is only one machine in this headless engine.", addweapon_object_string));
    runtime.register_sqfop(binary(4, "removeWeapon", t_object(), t_string(), "Removes the weapon (with its attachments and loaded magazines) from the unit, or one instance of it from a vehicle.", removeweapon_object_string));
    runtime.register_sqfop(binary(4, "removeWeaponGlobal", t_object(), t_string(), "Same as removeWeapon - there is only one machine in this headless engine.", removeweapon_object_string));
    runtime.register_sqfop(unary("removeAllWeapons", t_object(), "Removes all weapons (including the binocular, Throw and Put) and all magazines, loaded or stored, from the unit. Items stay.", removeallweapons_object));
    runtime.register_sqfop(binary(4, "addPrimaryWeaponItem", t_object(), t_string(), "Adds an attachment (muzzle, pointer, optic or bipod slot) or loads a magazine (rifle or grenade launcher muzzle) into the unit's primary weapon. Does nothing without a primary weapon." + cfg_note, addslotitem_object_string<&inv_state::primary, kind::primary>));
    runtime.register_sqfop(binary(4, "addSecondaryWeaponItem", t_object(), t_string(), "Adds an attachment or loads a magazine into the unit's secondary weapon." + cfg_note, addslotitem_object_string<&inv_state::secondary, kind::secondary>));
    runtime.register_sqfop(binary(4, "addHandgunItem", t_object(), t_string(), "Adds an attachment or loads a magazine into the unit's handgun." + cfg_note, addslotitem_object_string<&inv_state::handgun, kind::handgun>));
    runtime.register_sqfop(binary(4, "addBinocularItem", t_object(), t_string(), "Loads a magazine (eg. Laserbatteries) into the unit's binocular.", addslotitem_object_string<&inv_state::binocular, kind::binocular>));
    runtime.register_sqfop(binary(4, "removePrimaryWeaponItem", t_object(), t_string(), "Removes an attachment or loaded magazine of the given class from the unit's primary weapon.", removeslotitem_object_string<&inv_state::primary>));
    runtime.register_sqfop(binary(4, "removeSecondaryWeaponItem", t_object(), t_string(), "Removes an attachment or loaded magazine of the given class from the unit's secondary weapon.", removeslotitem_object_string<&inv_state::secondary>));
    runtime.register_sqfop(binary(4, "removeHandgunItem", t_object(), t_string(), "Removes an attachment or loaded magazine of the given class from the unit's handgun.", removeslotitem_object_string<&inv_state::handgun>));
    runtime.register_sqfop(binary(4, "removeBinocularItem", t_object(), t_string(), "Removes an attachment or loaded magazine of the given class from the unit's binocular.", removeslotitem_object_string<&inv_state::binocular>));
    runtime.register_sqfop(unary("removeAllPrimaryWeaponItems", t_object(), "Removes all attachments and loaded magazines from the unit's primary weapon.", slot_remove_items<&inv_state::primary>));
    runtime.register_sqfop(unary("removeAllSecondaryWeaponItems", t_object(), "Removes all attachments and loaded magazines from the unit's secondary weapon.", slot_remove_items<&inv_state::secondary>));
    runtime.register_sqfop(unary("removeAllHandgunItems", t_object(), "Removes all attachments and loaded magazines from the unit's handgun.", slot_remove_items<&inv_state::handgun>));
    runtime.register_sqfop(unary("removeAllBinocularItems", t_object(), "Removes all attachments and loaded magazines from the unit's binocular.", slot_remove_items<&inv_state::binocular>));
    runtime.register_sqfop(binary(4, "addWeaponItem", t_object(), t_array(), "[weapon, item, instant] or [weapon, [magazine, ammo, muzzle], instant]: adds an attachment or loads a magazine into the unit's weapon of the given class.", addweaponitem_object_array));
    runtime.register_sqfop(binary(4, "weaponAccessories", t_object(), t_string(), "Returns [muzzle, pointer, optic, bipod] of the unit's weapon of the given class ([\"\",\"\",\"\",\"\"] if it does not have it).", weaponaccessories_object_string));
    runtime.register_sqfop(unary("weapons", t_object(), "Returns the class names of the unit's weapons (primary, secondary, handgun, binocular, then Throw/Put if present), or of all of a vehicle's turret weapons.", weapons_object));
    runtime.register_sqfop(unary("weaponsItems", t_object(), "Returns [weapon, muzzle, pointer, optic, [magazine, ammo], [magazine2, ammo], bipod] for each of the unit's weapons (or a vehicle's turret weapons), [] for a muzzle without a magazine. Always 7 elements, the getUnitLoadout weapon format.", weaponsitems_object));
    runtime.register_sqfop(binary(4, "selectWeapon", t_object(), t_string(), "Selects the weapon (or grenade launcher muzzle) the unit or vehicle has as its current weapon. Nothing is animated in this headless engine.", selectweapon_object_string));
    runtime.register_sqfop(binary(4, "selectWeapon", t_object(), t_array(), "[weapon, muzzle, firemode]: selects the weapon and muzzle the unit has as its current weapon.", selectweapon_object_array));
    runtime.register_sqfop(unary("currentWeapon", t_object(), "Returns the unit's selected weapon - or, when nothing (still held) was selected, its primary weapon, handgun or launcher in that order - or \"\".", currentweapon_object));
    runtime.register_sqfop(unary("currentMuzzle", t_object(), "Returns the selected muzzle of the unit's current weapon (the weapon class for its own muzzle), or \"\".", currentmuzzle_object));
    runtime.register_sqfop(unary("currentMagazine", t_object(), "Returns the class name of the magazine loaded in the current weapon's selected muzzle, or \"\".", currentmagazine_object));
    runtime.register_sqfop(unary("weaponState", t_object(), "Returns [weapon, muzzle, firemode, magazine, ammoCount, roundReloadPhase, magazineReloadPhase] of the unit's current weapon (a vehicle: its selected or first turret weapon); [\"\",\"\",\"\",\"\",0,0,0] when there is none. Nothing reloads here: the phases are 0, roundReloadPhase -1 without a magazine. The fire mode is the one selectWeapon chose, else the first config mode, else \"Single\".", weaponstate_object));
    runtime.register_sqfop(unary("weaponState", t_array(), "weaponState [vehicle, turretPath, weapon, muzzle, firemode]: the state of the given (else selected, else first) weapon of the turret. For a unit the turret path is ignored.", weaponstate_array));
    runtime.register_sqfop(binary(4, "weaponState", t_object(), t_string(), "unit weaponState weaponOrMuzzle: the state of the given weapon (searched first) or muzzle.", weaponstate_object_string));
    runtime.register_sqfop(binary(4, "ammo", t_object(), t_string(), "Returns the ammo count of the magazine loaded in the given muzzle (weapon class or grenade launcher muzzle) of the unit, or of a vehicle weapon's first compatible turret magazine (needs config), 0 if none.", ammo_object_string));
    runtime.register_sqfop(binary(4, "setAmmo", t_object(), t_array(), "[muzzle, count]: sets the ammo count of the magazine loaded in the given muzzle, clamped to the magazine capacity.", setammo_object_array));
    runtime.register_sqfop(unary("someAmmo", t_object(), "Returns true when a weapon of the unit or vehicle has ammunition left: a loaded magazine or pylon with ammo, or a carried (unit) or turret (vehicle) magazine with ammo that one of the weapons takes. With a weapon missing from CfgWeapons any magazine is taken to fit. false without weapons and for objNull.", someammo_object));
    runtime.register_sqfop(unary("needReload", t_object(), "Returns 1 when the magazine of the unit's current weapon is empty or missing, 0 otherwise.", needreload_object));
    runtime.register_sqfop(unary("reload", t_object(), "Reloads every empty or unloaded weapon muzzle of the unit from a compatible magazine in its inventory (config list, or a magazine of the same class as the empty one). Instant - nothing is animated in this headless engine.", reload_object));

    // Magazines
    runtime.register_sqfop(binary(4, "addMagazine", t_object(), t_string(), "Adds a full magazine to the unit's uniform, vest or backpack (the first with room for it), or to a vehicle's driver turret. Full means CfgMagazines count, or the N of \"NRnd\" in the class name without config, else 1.", addmagazine_object_string));
    runtime.register_sqfop(binary(4, "addMagazine", t_object(), t_array(), "[magazine, ammo]: adds a magazine with the given ammo count to the unit's inventory or a vehicle's driver turret.", addmagazine_object_array));
    runtime.register_sqfop(binary(4, "addMagazineGlobal", t_object(), t_string(), "Same as addMagazine - there is only one machine in this headless engine.", addmagazine_object_string));
    runtime.register_sqfop(binary(4, "addMagazineGlobal", t_object(), t_array(), "Same as addMagazine - there is only one machine in this headless engine.", addmagazine_object_array));
    runtime.register_sqfop(binary(4, "addMagazines", t_object(), t_array(), "[magazine, count]: adds count full magazines to the unit's inventory.", addmagazines_object_array));
    runtime.register_sqfop(binary(4, "removeMagazine", t_object(), t_string(), "Removes one magazine of the given class, stored ones first, then a loaded one.", removemagazine_object_string));
    runtime.register_sqfop(binary(4, "removeMagazine", t_object(), t_array(), "[magazine, ammo]: removes one magazine of the given class with exactly that ammo count.", removemagazine_object_array));
    runtime.register_sqfop(binary(4, "removeMagazineGlobal", t_object(), t_string(), "Same as removeMagazine - there is only one machine in this headless engine.", removemagazine_object_string));
    runtime.register_sqfop(binary(4, "removeMagazines", t_object(), t_string(), "Removes all magazines of the given class, stored and loaded.", removemagazines_object_string));
    runtime.register_sqfop(unary("magazines", t_object(), "Returns the class names of the magazines stored in the unit's uniform, vest and backpack (not the loaded ones, not the empty ones), or of all of a vehicle's turret magazines.", magazines_list_object<magazines_value>));
    runtime.register_sqfop(unary("magazines", t_array(), "magazines [unit, includeEmpty]: magazines, with the unit's empty stored magazines when includeEmpty is true.", magazines_list_array<magazines_value>));
    runtime.register_sqfop(unary("magazinesAmmo", t_object(), "Returns [magazine, ammo] for every non-empty magazine stored in the unit's containers (or every vehicle turret magazine).", magazines_list_object<magazinesammo_value>));
    runtime.register_sqfop(unary("magazinesAmmo", t_array(), "magazinesAmmo [unit, includeEmpty]: magazinesAmmo, with the unit's empty stored magazines when includeEmpty is true.", magazines_list_array<magazinesammo_value>));
    runtime.register_sqfop(unary("magazinesAmmoFull", t_object(), "Returns [magazine, ammo, loaded, type, location] for every magazine of the unit: loaded ones first, empty or not (type 1 primary, 2 handgun, 4 secondary, 4096 binocular, location the muzzle), then the non-empty stored ones (type -1, location \"Uniform\"/\"Vest\"/\"Backpack\").", magazines_list_object<magazinesammofull_value>));
    runtime.register_sqfop(unary("magazinesAmmoFull", t_array(), "magazinesAmmoFull [unit, includeEmpty]: magazinesAmmoFull, with the unit's empty stored magazines when includeEmpty is true.", magazines_list_array<magazinesammofull_value>));

    // Clothing and containers
    runtime.register_sqfop(unary("uniform", t_object(), "Returns the class name of the unit's uniform, or \"\".", worn_class<&inv_state::uniform>));
    runtime.register_sqfop(unary("vest", t_object(), "Returns the class name of the unit's vest, or \"\".", worn_class<&inv_state::vest>));
    runtime.register_sqfop(unary("backpack", t_object(), "Returns the class name of the unit's backpack, or \"\".", worn_class<&inv_state::backpack>));
    runtime.register_sqfop(unary("headgear", t_object(), "Returns the class name of the unit's headgear, or \"\".", string_slot<&inv_state::headgear>));
    runtime.register_sqfop(unary("goggles", t_object(), "Returns the class name of the unit's goggles, or \"\".", string_slot<&inv_state::goggles>));
    runtime.register_sqfop(unary("hmd", t_object(), "Returns the class name of the unit's head mounted display (NVG slot), or \"\".", hmd_object));
    runtime.register_sqfop(unary("uniformContainer", t_object(), "Returns the container object of the unit's uniform (objNull without one). The cargo commands (itemCargo, addItemCargoGlobal, ...) work on it and change the uniform's content.", worn_container<&inv_state::uniform>));
    runtime.register_sqfop(unary("vestContainer", t_object(), "Returns the container object of the unit's vest (objNull without one).", worn_container<&inv_state::vest>));
    runtime.register_sqfop(unary("backpackContainer", t_object(), "Returns the container object of the unit's backpack (objNull without one).", worn_container<&inv_state::backpack>));
    runtime.register_sqfop(unary("unitBackpack", t_object(), "Returns the container object of the unit's backpack (objNull without one).", worn_container<&inv_state::backpack>));
    runtime.register_sqfop(unary("uniformItems", t_object(), "Returns the class names of everything in the unit's uniform (items, weapons, magazines).", worn_items<&inv_state::uniform>));
    runtime.register_sqfop(unary("vestItems", t_object(), "Returns the class names of everything in the unit's vest (items, weapons, magazines).", worn_items<&inv_state::vest>));
    runtime.register_sqfop(unary("backpackItems", t_object(), "Returns the class names of everything in the unit's backpack (items, weapons, magazines).", worn_items<&inv_state::backpack>));
    runtime.register_sqfop(unary("uniformMagazines", t_object(), "Returns the class names of the magazines in the unit's uniform.", worn_magazines<&inv_state::uniform>));
    runtime.register_sqfop(unary("vestMagazines", t_object(), "Returns the class names of the magazines in the unit's vest.", worn_magazines<&inv_state::vest>));
    runtime.register_sqfop(unary("backpackMagazines", t_object(), "Returns the class names of the magazines in the unit's backpack.", worn_magazines<&inv_state::backpack>));
    runtime.register_sqfop(binary(4, "forceAddUniform", t_object(), t_string(), "Puts the uniform on the unit, replacing (and emptying) the old one.", wear_object_string<kind::uniform>));
    runtime.register_sqfop(binary(4, "addUniform", t_object(), t_string(), "Puts the uniform on the unit, replacing (and emptying) the old one. Side restrictions of uniforms are not modelled, so this is the same as forceAddUniform.", wear_object_string<kind::uniform>));
    runtime.register_sqfop(binary(4, "addVest", t_object(), t_string(), "Puts the vest on the unit, replacing (and emptying) the old one.", wear_object_string<kind::vest>));
    runtime.register_sqfop(binary(4, "addBackpack", t_object(), t_string(), "Puts the backpack on the unit, replacing the old one (which Arma drops on the ground - there is no ground to drop it on here, so it is gone). Backpack presets come filled with their config content.", wear_object_string<kind::backpack>));
    runtime.register_sqfop(binary(4, "addBackpackGlobal", t_object(), t_string(), "Same as addBackpack - there is only one machine in this headless engine.", wear_object_string<kind::backpack>));
    runtime.register_sqfop(binary(4, "addHeadgear", t_object(), t_string(), "Puts the headgear on the unit, replacing the old one.", wear_object_string<kind::headgear>));
    runtime.register_sqfop(binary(4, "addGoggles", t_object(), t_string(), "Puts the goggles on the unit, replacing the old ones.", wear_object_string<kind::goggles>));
    runtime.register_sqfop(unary("removeUniform", t_object(), "Removes the unit's uniform with its content.", worn_remove<&inv_state::uniform>));
    runtime.register_sqfop(unary("removeVest", t_object(), "Removes the unit's vest with its content.", worn_remove<&inv_state::vest>));
    runtime.register_sqfop(unary("removeBackpack", t_object(), "Removes the unit's backpack with its content.", worn_remove<&inv_state::backpack>));
    runtime.register_sqfop(unary("removeBackpackGlobal", t_object(), "Same as removeBackpack - there is only one machine in this headless engine.", worn_remove<&inv_state::backpack>));
    runtime.register_sqfop(unary("removeHeadgear", t_object(), "Removes the unit's headgear.", string_slot_remove<&inv_state::headgear>));
    runtime.register_sqfop(unary("removeGoggles", t_object(), "Removes the unit's goggles.", string_slot_remove<&inv_state::goggles>));
    runtime.register_sqfop(unary("removeAllContainers", t_object(), "Removes the unit's uniform, vest and backpack with their content.", removeallcontainers_object));
    runtime.register_sqfop(unary("clearAllItemsFromBackpack", t_object(), "Removes everything from the unit's backpack.", clearallitemsfrombackpack_object));

    // Items
    runtime.register_sqfop(binary(4, "addItem", t_object(), t_string(), "Adds the item (or magazine/weapon) to the unit's uniform, vest or backpack, the first with room for it. Linked items are not linked - see assignItem/linkItem.", additem_object_string));
    runtime.register_sqfop(binary(4, "removeItem", t_object(), t_string(), "Removes one of the given class from the unit's uniform, vest or backpack, or an assigned one when none is stored.", removeitem_object_string));
    runtime.register_sqfop(binary(4, "removeItems", t_object(), t_string(), "Removes all of the given class from the unit's uniform, vest and backpack.", removeitems_object_string));
    runtime.register_sqfop(binary(4, "addItemToUniform", t_object(), t_string(), "Adds the item (magazines with full ammo, weapons bare) to the unit's uniform if it has one with room for it (maximumLoad/mass from config, unlimited when unknown).", additemto_object_string<&inv_state::uniform>));
    runtime.register_sqfop(binary(4, "addItemToVest", t_object(), t_string(), "Adds the item (magazines with full ammo, weapons bare) to the unit's vest if it has one with room for it.", additemto_object_string<&inv_state::vest>));
    runtime.register_sqfop(binary(4, "addItemToBackpack", t_object(), t_string(), "Adds the item (magazines with full ammo, weapons bare) to the unit's backpack if it has one with room for it.", additemto_object_string<&inv_state::backpack>));
    runtime.register_sqfop(binary(4, "removeItemFromUniform", t_object(), t_string(), "Removes one of the given class from the unit's uniform.", removeitemfrom_object_string<&inv_state::uniform>));
    runtime.register_sqfop(binary(4, "removeItemFromVest", t_object(), t_string(), "Removes one of the given class from the unit's vest.", removeitemfrom_object_string<&inv_state::vest>));
    runtime.register_sqfop(binary(4, "removeItemFromBackpack", t_object(), t_string(), "Removes one of the given class from the unit's backpack.", removeitemfrom_object_string<&inv_state::backpack>));
    runtime.register_sqfop(binary(4, "canAddItemToUniform", t_object(), t_string(), "Whether the unit has a uniform with room for the item (true when masses/maximumLoad are unknown).", canaddto_object_any<&inv_state::uniform>));
    runtime.register_sqfop(binary(4, "canAddItemToUniform", t_object(), t_array(), "[item, count]: whether the unit has a uniform with room for count items.", canaddto_object_any<&inv_state::uniform>));
    runtime.register_sqfop(binary(4, "canAddItemToVest", t_object(), t_string(), "Whether the unit has a vest with room for the item (true when masses/maximumLoad are unknown).", canaddto_object_any<&inv_state::vest>));
    runtime.register_sqfop(binary(4, "canAddItemToVest", t_object(), t_array(), "[item, count]: whether the unit has a vest with room for count items.", canaddto_object_any<&inv_state::vest>));
    runtime.register_sqfop(binary(4, "canAddItemToBackpack", t_object(), t_string(), "Whether the unit has a backpack with room for the item (true when masses/maximumLoad are unknown).", canaddto_object_any<&inv_state::backpack>));
    runtime.register_sqfop(binary(4, "canAddItemToBackpack", t_object(), t_array(), "[item, count]: whether the unit has a backpack with room for count items.", canaddto_object_any<&inv_state::backpack>));
    runtime.register_sqfop(binary(4, "canAdd", t_object(), t_string(), "Whether the item fits into the unit's uniform, vest or backpack (or into a container/vehicle's cargo).", canadd_object_any));
    runtime.register_sqfop(binary(4, "canAdd", t_object(), t_array(), "[item, count]: whether count items fit into the unit's uniform, vest or backpack (or into a container/vehicle's cargo).", canadd_object_any));
    runtime.register_sqfop(unary("items", t_object(), "Returns the class names of all items (not weapons or magazines) in the unit's uniform, vest and backpack.", items_object));
    runtime.register_sqfop(unary("itemsWithMagazines", t_object(), "Returns the class names of all items and magazines in the unit's uniform, vest and backpack.", itemswithmagazines_object));
    runtime.register_sqfop(unary("removeAllItems", t_object(), "Removes all items (not magazines or weapons) from the unit's uniform, vest and backpack. Assigned items stay.", removeallitems_object));
    runtime.register_sqfop(unary("removeAllItemsWithMagazines", t_object(), "Removes all items and magazines from the unit's uniform, vest and backpack.", removeallitemswithmagazines_object));

    // Linked items
    runtime.register_sqfop(binary(4, "linkItem", t_object(), t_string(), "Creates the item and links it into its slot (map, gps/terminal, radio, compass, watch, NVG, also headgear, goggles and binocular), replacing what was there. A class nothing is known about goes into the first free linked slot." + cfg_note, linkitem_object_string));
    runtime.register_sqfop(binary(4, "unlinkItem", t_object(), t_string(), "Removes the item from its linked slot.", unlinkitem_object_string));
    runtime.register_sqfop(binary(4, "assignItem", t_object(), t_string(), "Moves the item from the unit's uniform, vest or backpack into its linked slot.", assignitem_object_string));
    runtime.register_sqfop(binary(4, "unassignItem", t_object(), t_string(), "Moves the item from its linked slot into the unit's uniform, vest or backpack (it is lost when there is no room).", unassignitem_object_string));
    runtime.register_sqfop(unary("assignedItems", t_object(), "Returns the unit's linked items (map, compass, watch, radio, gps, NVG) followed by its binocular.", assigneditems_object));
    runtime.register_sqfop(unary("removeAllAssignedItems", t_object(), "Removes everything in assignedItems from the unit: the linked items (map, gps, radio, compass, watch, NVG) and the binocular with its magazine. Headgear and goggles stay.", removeallassigneditems_object));
    runtime.register_sqfop(unary("removeAllAssignedItems", t_array(), "removeAllAssignedItems [unit, allItems, includeBinocs]: removes the linked items, with allItems (default false) also headgear and goggles, with includeBinocs (default true) also the binocular.", removeallassigneditems_array));

    // Load
    runtime.register_sqfop(unary("load", t_object(), "Returns the mass the unit carries as a fraction of CfgInventoryGlobalVariable >> maxSoldierLoad (1000 without config), or a container/vehicle's cargo mass as a fraction of its maximumLoad. Masses come from config only, so this is 0 without one.", load_object));
    runtime.register_sqfop(unary("loadAbs", t_object(), "Returns the absolute mass the unit carries, or of a container/vehicle's cargo (0 without config).", loadabs_object));
    runtime.register_sqfop(unary("loadUniform", t_object(), "Returns the mass of the unit's uniform content as a fraction of its maximumLoad (0 without a uniform or config).", worn_load<&inv_state::uniform>));
    runtime.register_sqfop(unary("loadVest", t_object(), "Returns the mass of the unit's vest content as a fraction of its maximumLoad (0 without a vest or config).", worn_load<&inv_state::vest>));
    runtime.register_sqfop(unary("loadBackpack", t_object(), "Returns the mass of the unit's backpack content as a fraction of its maximumLoad (0 without a backpack or config).", worn_load<&inv_state::backpack>));
    runtime.register_sqfop(unary("maxLoad", t_object(), "Returns a container/vehicle's maximumLoad (config or setMaxLoad, 0 when unknown), or maxSoldierLoad for a unit.", maxload_object));
    runtime.register_sqfop(binary(4, "setMaxLoad", t_object(), t_scalar(), "Sets a container/vehicle's maximumLoad.", setmaxload_object_scalar));
    runtime.register_sqfop(unary("getContainerMaxLoad", t_string(), "Returns the maximumLoad of a uniform, vest or backpack class from config, 0 when unknown.", getcontainermaxload_string));

    // Cargo
    runtime.register_sqfop(binary(4, "addItemCargo", t_object(), t_array(), "[item, count]: adds items to the object's cargo, ignoring its capacity like Arma does. Magazines, weapons, uniforms/vests (as containers) and backpacks given here are stored as such." + cfg_note, additemcargo_object_array));
    runtime.register_sqfop(binary(4, "addItemCargoGlobal", t_object(), t_array(), "Same as addItemCargo - there is only one machine in this headless engine.", additemcargo_object_array));
    runtime.register_sqfop(binary(4, "addMagazineCargo", t_object(), t_array(), "[magazine, count]: adds full magazines to the object's cargo.", addroutedcargo_object_array<route::magazine>));
    runtime.register_sqfop(binary(4, "addMagazineCargoGlobal", t_object(), t_array(), "Same as addMagazineCargo - there is only one machine in this headless engine.", addroutedcargo_object_array<route::magazine>));
    runtime.register_sqfop(binary(4, "addMagazineAmmoCargo", t_object(), t_array(), "[magazine, count, ammo]: adds count magazines with the given ammo count to the object's cargo.", addmagazineammocargo_object_array));
    runtime.register_sqfop(binary(4, "addWeaponCargo", t_object(), t_array(), "[weapon, count]: adds weapons to the object's cargo.", addroutedcargo_object_array<route::weapon>));
    runtime.register_sqfop(binary(4, "addWeaponCargoGlobal", t_object(), t_array(), "Same as addWeaponCargo - there is only one machine in this headless engine.", addroutedcargo_object_array<route::weapon>));
    runtime.register_sqfop(binary(4, "addBackpackCargo", t_object(), t_array(), "[backpack, count]: adds backpacks (each a container, presets filled from config) to the object's cargo.", addroutedcargo_object_array<route::backpack>));
    runtime.register_sqfop(binary(4, "addBackpackCargoGlobal", t_object(), t_array(), "Same as addBackpackCargo - there is only one machine in this headless engine.", addroutedcargo_object_array<route::backpack>));
    runtime.register_sqfop(binary(4, "addWeaponWithAttachmentsCargo", t_object(), t_array(), "[[weapon, muzzle, pointer, optic, [magazine, ammo], [magazine2, ammo], bipod], count]: adds weapons with attachments and loaded magazines to the object's cargo.", addweaponwithattachmentscargo_object_array));
    runtime.register_sqfop(binary(4, "addWeaponWithAttachmentsCargoGlobal", t_object(), t_array(), "Same as addWeaponWithAttachmentsCargo - there is only one machine in this headless engine.", addweaponwithattachmentscargo_object_array));
    runtime.register_sqfop(unary("itemCargo", t_object(), "Returns the class names of the items in the object's cargo, one entry per item (uniforms and vests included).", itemcargo_object));
    runtime.register_sqfop(unary("magazineCargo", t_object(), "Returns the class names of the magazines in the object's cargo, one entry per magazine.", magazinecargo_object));
    runtime.register_sqfop(unary("weaponCargo", t_object(), "Returns the class names of the weapons in the object's cargo, one entry per weapon.", weaponcargo_object));
    runtime.register_sqfop(unary("backpackCargo", t_object(), "Returns the class names of the backpacks in the object's cargo, one entry per backpack.", backpackcargo_object));
    runtime.register_sqfop(unary("magazinesAmmoCargo", t_object(), "Returns [magazine, ammo] for every magazine in the object's cargo.", magazinesammocargo_object));
    runtime.register_sqfop(unary("weaponsItemsCargo", t_object(), "Returns a weaponsItems entry ([weapon, muzzle, pointer, optic, [magazine, ammo], [magazine2, ammo], bipod]) for every weapon in the object's cargo.", weaponsitemscargo_object));
    runtime.register_sqfop(unary("getItemCargo", t_object(), "Returns [[class names], [counts]] of the items in the object's cargo.", getitemcargo_object));
    runtime.register_sqfop(unary("getMagazineCargo", t_object(), "Returns [[class names], [counts]] of the magazines in the object's cargo.", getmagazinecargo_object));
    runtime.register_sqfop(unary("getWeaponCargo", t_object(), "Returns [[class names], [counts]] of the weapons in the object's cargo.", getweaponcargo_object));
    runtime.register_sqfop(unary("getBackpackCargo", t_object(), "Returns [[class names], [counts]] of the backpacks in the object's cargo.", getbackpackcargo_object));
    runtime.register_sqfop(unary("everyContainer", t_object(), "Returns [class name, container object] for every uniform, vest and backpack in the object's cargo - or worn by the unit.", everycontainer_object));
    runtime.register_sqfop(unary("everyBackpack", t_object(), "Returns the container objects of the backpacks in the object's cargo - for a unit, its worn backpack.", everybackpack_object));
    runtime.register_sqfop(unary("firstBackpack", t_object(), "Returns the container object of the first backpack in the object's cargo (the worn one for a unit), objNull if none.", firstbackpack_object));
    runtime.register_sqfop(unary("clearItemCargo", t_object(), "Removes all items (uniforms and vests included) from the object's cargo.", clearitemcargo_object));
    runtime.register_sqfop(unary("clearItemCargoGlobal", t_object(), "Same as clearItemCargo - there is only one machine in this headless engine.", clearitemcargo_object));
    runtime.register_sqfop(unary("clearMagazineCargo", t_object(), "Removes all magazines from the object's cargo.", clearmagazinecargo_object));
    runtime.register_sqfop(unary("clearMagazineCargoGlobal", t_object(), "Same as clearMagazineCargo - there is only one machine in this headless engine.", clearmagazinecargo_object));
    runtime.register_sqfop(unary("clearWeaponCargo", t_object(), "Removes all weapons from the object's cargo.", clearweaponcargo_object));
    runtime.register_sqfop(unary("clearWeaponCargoGlobal", t_object(), "Same as clearWeaponCargo - there is only one machine in this headless engine.", clearweaponcargo_object));
    runtime.register_sqfop(unary("clearBackpackCargo", t_object(), "Removes all backpacks from the object's cargo.", clearbackpackcargo_object));
    runtime.register_sqfop(unary("clearBackpackCargoGlobal", t_object(), "Same as clearBackpackCargo - there is only one machine in this headless engine.", clearbackpackcargo_object));

    // Vehicle magazines, turrets and pylons
    runtime.register_sqfop(unary("magazinesAllTurrets", t_object(), "Returns [magazine, turret path, ammo, id, creator] for every turret magazine of the vehicle (config Turrets, addMagazine/addMagazineTurret). Pylon magazines are listed by getPylonMagazines.", magazinesallturrets_object));
    runtime.register_sqfop(binary(4, "addMagazineTurret", t_object(), t_array(), "[magazine, turret path, ammo]: adds a magazine to the vehicle turret.", addmagazineturret_object_array));
    runtime.register_sqfop(binary(4, "removeMagazineTurret", t_object(), t_array(), "[magazine, turret path]: removes one magazine of the class from the vehicle turret.", removemagazinesturret_object_array<false>));
    runtime.register_sqfop(binary(4, "removeMagazinesTurret", t_object(), t_array(), "[magazine, turret path]: removes all magazines of the class from the vehicle turret.", removemagazinesturret_object_array<true>));
    runtime.register_sqfop(binary(4, "addWeaponTurret", t_object(), t_array(), "[weapon, turret path]: adds a weapon to the vehicle turret.", addweaponturret_object_array));
    runtime.register_sqfop(binary(4, "removeWeaponTurret", t_object(), t_array(), "[weapon, turret path]: removes the weapon from the vehicle turret.", removeweaponturret_object_array));
    runtime.register_sqfop(binary(4, "weaponsTurret", t_object(), t_array(), "Returns the weapons of the given vehicle turret path.", weaponsturret_object_array));
    runtime.register_sqfop(binary(4, "magazinesTurret", t_object(), t_array(), "turretPath or [turretPath, includeEmpty]: returns the magazines of the given vehicle turret.", magazinesturret_object_array));
    runtime.register_sqfop(binary(4, "magazineTurretAmmo", t_object(), t_array(), "[magazine, turret path]: returns the ammo count of the first such turret magazine, 0 if none.", magazineturretammo_object_array));
    runtime.register_sqfop(binary(4, "setMagazineTurretAmmo", t_object(), t_array(), "[magazine, ammo, turret path]: sets the ammo count of the first such turret magazine.", setmagazineturretammo_object_array));
    runtime.register_sqfop(binary(4, "setVehicleAmmo", t_object(), t_scalar(), "Sets every magazine of the vehicle (turrets and pylons) or unit (loaded and stored) to the given fraction of its capacity.", setvehicleammo_object_scalar));
    runtime.register_sqfop(binary(4, "setVehicleAmmoDef", t_object(), t_scalar(), "Same as setVehicleAmmo - magazines are scaled relative to their own capacity either way.", setvehicleammo_object_scalar));
    runtime.register_sqfop(binary(4, "setAmmoCargo", t_object(), t_scalar(), "Sets the vehicle's ammo cargo level (0..1) as read back by getAmmoCargo.", setammocargo_object_scalar));
    runtime.register_sqfop(unary("getAmmoCargo", t_object(), "Returns the vehicle's ammo cargo level: what setAmmoCargo set, else 1 for a config transportAmmo vehicle, else 0.", getammocargo_object));
    runtime.register_sqfop(unary("getPylonMagazines", t_object(), "Returns the magazine of every pylon of the vehicle (\"\" for empty ones). Pylons come from config (Components >> TransportPylonsComponent) or from setPylonLoadout.", getpylonmagazines_object));
    runtime.register_sqfop(binary(4, "ammoOnPylon", t_object(), t_scalar(), "Returns the ammo count on the pylon (1-based index), 0 if none.", ammoonpylon_object_any));
    runtime.register_sqfop(binary(4, "ammoOnPylon", t_object(), t_string(), "Returns the ammo count on the named pylon, 0 if none.", ammoonpylon_object_any));
    runtime.register_sqfop(binary(4, "setAmmoOnPylon", t_object(), t_array(), "[pylon, ammo]: sets the ammo count on the pylon (index or name).", setammoonpylon_object_array));
    runtime.register_sqfop(binary(4, "setPylonLoadout", t_object(), t_array(), "[pylon, magazine, forced, turret]: puts a full magazine on the pylon (index or name). Returns true on success. A vehicle without config pylons gets pylons up to the index set (nothing else could create them here); config pylons are fixed.", setpylonloadout_object_array));
    runtime.register_sqfop(binary(4, "getCompatiblePylonMagazines", t_object(), t_scalar(), "Returns the CfgMagazines classes whose hardpoints match the pylon's (config only, [] without one).", getcompatiblepylonmagazines_object_any));
    runtime.register_sqfop(binary(4, "getCompatiblePylonMagazines", t_object(), t_string(), "Returns the CfgMagazines classes whose hardpoints match the named pylon's (config only).", getcompatiblepylonmagazines_object_any));
    runtime.register_sqfop(binary(4, "getCompatiblePylonMagazines", t_string(), t_scalar(), "Returns the CfgMagazines classes whose hardpoints match the given pylon of the CfgVehicles class (config only).", getcompatiblepylonmagazines_string_any));
    runtime.register_sqfop(binary(4, "getCompatiblePylonMagazines", t_string(), t_string(), "Returns the CfgMagazines classes whose hardpoints match the named pylon of the CfgVehicles class (config only).", getcompatiblepylonmagazines_string_any));

    // Compatible magazines
    runtime.register_sqfop(unary("compatibleMagazines", t_string(), "Returns every magazine the weapon loads, in any muzzle: each muzzle's magazines[] and the CfgMagazineWells entries of its magazineWell[], without duplicates. Given a CfgAmmo class instead, every CfgMagazines class firing that ammo (none for submunition or missile ammo). Config only: [] for classes the loaded config does not have.", compatiblemagazines_string));
    runtime.register_sqfop(unary("compatibleMagazines", t_array(), "compatibleMagazines [weapon, muzzle]: the magazines of one muzzle (\"this\" or the weapon's own name for the primary one), see the STRING variant; [] for an unknown muzzle.", compatiblemagazines_array));

    // Artillery
    const std::string arty_rule = " A turret magazine is artillery ammunition when a weapon of its turret loads it and its CfgAmmo has artilleryLock - without config for the magazine, when that weapon fires artilleryLock ammo, and without any config, when the weapon's or magazine's class name is an artillery one (mortar, howitzer, MLRS, _Mo_ shells, ...). Units seated in a vehicle stand for it.";
    const std::string arty_range = " Range: high angle fire (45 degrees to the turret's maxElev, 80 if unknown) without air friction, so each fire mode with velocity v = initSpeed * artilleryCharge reaches v^2 sin(2 maxElev) / g to v^2 / g, in 2D; without an initSpeed in config the band is 50 m to 40 km. The gun must be alive and crewed, and the magazine (exact class name) must have rounds left.";
    runtime.register_sqfop(unary("getArtilleryAmmo", t_array(), "Returns the magazine classes, each once, with rounds left that the given vehicles can fire as artillery." + arty_rule, getartilleryammo_array));
    runtime.register_sqfop(binary(4, "inRangeOfArtillery", t_array(), t_array(), "pos inRangeOfArtillery [units, magazine]: true when every unit can fire the magazine at pos (so also for no units)." + arty_range + arty_rule, inrangeofartillery_array_array));
    runtime.register_sqfop(binary(4, "doArtilleryFire", t_object(), t_array(), "unit doArtilleryFire [pos, magazine, rounds]: fires the burst at once if the unit can reach pos (see inRangeOfArtillery), taking the rounds from the first such magazine - never more than it holds, as in Arma a mission ends when the gun has to reload - and at least one round. The gun selects the firing weapon. There is no projectile or impact.", doartilleryfire_any_array));
    runtime.register_sqfop(binary(4, "doArtilleryFire", t_array(), t_array(), "[unit, ...] doArtilleryFire [pos, magazine, rounds]: only the first unit fires, see the OBJECT variant.", doartilleryfire_any_array));
    runtime.register_sqfop(binary(4, "getArtilleryETA", t_object(), t_array(), "unit getArtilleryETA [pos, magazine]: flight time in seconds of the high angle shot of the slowest fire mode reaching pos, -1 when the unit cannot fire the magazine there (see inRangeOfArtillery). The default 50 m to 40 km band flies at the velocity whose maximum range is 40 km.", getartilleryeta_object_array));

    // Loadouts
    runtime.register_sqfop(unary("getUnitLoadout", t_object(), "Returns the unit's loadout in Arma's layout: [primary, secondary, handgun, [uniform, content], [vest, content], [backpack, content], headgear, goggles, binocular, [map, gps, radio, compass, watch, NVG]] with weapons as [weapon, muzzle, pointer, optic, [magazine, ammo], [magazine2, ammo], bipod] and content entries [item, count], [container, isBackpack] (one per stored uniform/vest/backpack), [magazine, count, ammo] or [[weapon...], count].", getunitloadout_object));
    runtime.register_sqfop(unary("getUnitLoadout", t_array(), "[unit, fullMagazines]: getUnitLoadout, with magazines reported full when fullMagazines is true.", getunitloadout_array));
    runtime.register_sqfop(unary("getUnitLoadout", t_string(), "Returns the default loadout of a CfgVehicles unit class (config only, [] without one).", getunitloadout_string));
    runtime.register_sqfop(unary("getUnitLoadout", t_config(), "Returns the default loadout of a CfgVehicles unit config class.", getunitloadout_config));
    runtime.register_sqfop(binary(4, "setUnitLoadout", t_object(), t_array(), "Applies a getUnitLoadout array (or [loadout, fullMagazines]) to the unit: [] / \"\" elements empty the slot, nil elements keep what the unit has.", setunitloadout_object_array));
    runtime.register_sqfop(binary(4, "setUnitLoadout", t_object(), t_string(), "Gives the unit the default loadout of a CfgVehicles unit class (config only).", setunitloadout_object_string));
    runtime.register_sqfop(binary(4, "setUnitLoadout", t_object(), t_config(), "Gives the unit the default loadout of a CfgVehicles unit config class.", setunitloadout_object_config));
}
