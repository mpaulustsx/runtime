// Screen geometry, map controls, titles/cut layers, loading screen and the
// UI commands that have no observable effect without a renderer (drawing,
// sound, camera effects, user input), which become documented no-ops that
// accept Arma's argument forms and return what Arma returns.
#include "ui_common.h"
#include "d_object.h"
#include "d_text.h"

#include "../runtime/d_array.h"
#include "../runtime/d_boolean.h"
#include "../runtime/d_scalar.h"
#include "../runtime/d_string.h"
#include "../runtime/logging.h"
#include "../runtime/runtime.h"
#include "../runtime/sqfop.h"

#include <algorithm>
#include <cmath>

namespace err = logmessage::runtime;
using namespace sqf::runtime;
using namespace sqf::types;
using namespace sqf::operators::ui;

namespace
{
    // ---- screen geometry ---------------------------------------------------------------
    value safezonex_(runtime& runtime) { return safezone_x; }
    value safezoney_(runtime& runtime) { return safezone_y; }
    value safezonew_(runtime& runtime) { return safezone_w; }
    value safezoneh_(runtime& runtime) { return safezone_h; }
    value pixelw_(runtime& runtime) { return safezone_w / screen_width_px; }
    value pixelh_(runtime& runtime) { return safezone_h / screen_height_px; }
    value getresolution_(runtime& runtime)
    {
        return std::vector<value>{ screen_width_px, screen_height_px, screen_width_px, screen_height_px, screen_width_px / screen_height_px, interface_scale };
    }
    value getmouseposition_(runtime& runtime)
    {
        auto& mouse = storage(runtime).mouse_position;
        return std::vector<value>{ mouse[0], mouse[1] };
    }
    value setmouseposition_array(runtime& runtime, value::cref right)
    {
        float x = 0, y = 0;
        if (!get_position2d(right, x, y)) { error_array_size(runtime, 2, right.data<d_array>()->size()); return {}; }
        storage(runtime).mouse_position = { x, y };
        return {};
    }
    value ctrlsetmouseposition_control_array(runtime& runtime, value::cref left, value::cref right)
    {
        // The position is relative to the control; the mouse lands at that
        // spot of the control's committed rectangle.
        auto control = as_ctrl(left);
        float x = 0, y = 0;
        if (!get_position2d(right, x, y)) { error_array_size(runtime, 2, right.data<d_array>()->size()); return {}; }
        if (!control) { return {}; }
        auto& rect = control->position_committed;
        storage(runtime).mouse_position = { rect[0] + x * rect[2], rect[1] + y * rect[3] };
        return {};
    }
    value positioncameratoworld_array(runtime& runtime, value::cref right)
    {
        // The headless camera rests at [0,0,0] AGL looking north with no
        // tilt: camera space x (right), y (up), z (forward) maps to world
        // x (east), z (up), y (north).
        auto array = right.data<d_array>();
        if (array->size() != 3) { error_array_size(runtime, 3, array->size()); return {}; }
        float pos[3] = { 0, 0, 0 };
        for (size_t i = 0; i < 3; ++i)
        {
            if (!get_number(array->at(i), pos[i])) { error_element_type(runtime, i, t_scalar(), array->at(i).type()); return {}; }
        }
        return std::vector<value>{ pos[0], pos[2], pos[1] };
    }
    value worldtoscreen_array(runtime& runtime, value::cref right) { return std::vector<value>{}; }
    value screentoworld_array(runtime& runtime, value::cref right) { return std::vector<value>{ 0.0f, 0.0f, 0.0f }; }

    // ---- map controls ------------------------------------------------------------------
    struct map_view
    {
        float center_x, center_y;     // world position at the control centre
        float meters_x, meters_y;     // metres per screen unit
        float screen_x, screen_y;     // control centre on screen
    };
    // The visible world height is map_scale * worldSize over the control's
    // height; one screen x unit is 4/3 of a y unit wide on the 16:9 screen.
    map_view view_of(runtime& runtime, const ctrl_ptr& control)
    {
        const auto& rect = control->position_committed;
        const float height = rect[3] > 0 ? rect[3] : 1.0f;
        const float width = rect[2] > 0 ? rect[2] : 1.0f;
        map_view view{};
        view.center_x = control->map_center[0];
        view.center_y = control->map_center[1];
        view.meters_y = std::max(control->map_scale, 0.0001f) * world_size(runtime) / height;
        view.meters_x = view.meters_y * (4.0f / 3.0f);
        view.screen_x = rect[0] + width / 2.0f;
        view.screen_y = rect[1] + height / 2.0f;
        return view;
    }
    bool world_position(value::cref val, float& x, float& y)
    {
        if (val.is<t_object>())
        {
            auto object = val.data<d_object>()->value();
            if (!object) { return false; }
            x = object->position().x;
            y = object->position().y;
            return true;
        }
        return get_position2d(val, x, y);
    }
    value map_world_to_screen(runtime& runtime, value::cref left, value::cref right)
    {
        auto control = as_ctrl(left);
        float x = 0, y = 0;
        if (!world_position(right, x, y))
        {
            runtime.__logmsg(err::WarningMessage(diag(runtime), "UI", "Expected a position [x, y] or [x, y, z]."));
            return std::vector<value>{ 0.0f, 0.0f };
        }
        if (!control) { return std::vector<value>{ 0.0f, 0.0f }; }
        auto view = view_of(runtime, control);
        return std::vector<value>{ view.screen_x + (x - view.center_x) / view.meters_x, view.screen_y - (y - view.center_y) / view.meters_y };
    }
    bool map_screen_to_world(runtime& runtime, value::cref left, value::cref right, float& x, float& y)
    {
        auto control = as_ctrl(left);
        float sx = 0, sy = 0;
        x = y = 0;
        if (!get_position2d(right, sx, sy))
        {
            runtime.__logmsg(err::WarningMessage(diag(runtime), "UI", "Expected a screen position [x, y]."));
            return false;
        }
        if (!control) { return false; }
        auto view = view_of(runtime, control);
        x = view.center_x + (sx - view.screen_x) * view.meters_x;
        y = view.center_y - (sy - view.screen_y) * view.meters_y;
        return true;
    }
    value ctrlmapscreentoworld_control_array(runtime& runtime, value::cref left, value::cref right)
    {
        float x = 0, y = 0;
        map_screen_to_world(runtime, left, right, x, y);
        return std::vector<value>{ x, y };
    }
    value posscreentoworld_control_array(runtime& runtime, value::cref left, value::cref right)
    {
        float x = 0, y = 0;
        map_screen_to_world(runtime, left, right, x, y);
        return std::vector<value>{ x, y, 0.0f };
    }
    value ctrlmapscale_control(runtime& runtime, value::cref right) { auto c = as_ctrl(right); return c ? c->map_scale : 0.0f; }
    // [time, zoom, position]
    bool queue_map_animation(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        auto array = get_array(right);
        if (array->size() != 3) { error_array_size(runtime, 3, array->size()); return false; }
        float time = 0, zoom = 0, x = 0, y = 0;
        if (!get_number(array->at(0), time)) { error_element_type(runtime, 0, t_scalar(), array->at(0).type()); return false; }
        if (!get_number(array->at(1), zoom)) { error_element_type(runtime, 1, t_scalar(), array->at(1).type()); return false; }
        if (!world_position(array->at(2), x, y)) { error_element_type(runtime, 2, t_array(), array->at(2).type()); return false; }
        if (control) { control->map_animations.push_back({ zoom, { x, y } }); }
        return true;
    }
    void commit_map_animations(const ctrl_ptr& control)
    {
        if (!control) { return; }
        // No animation: the final queued view is applied immediately.
        for (auto& step : control->map_animations)
        {
            control->map_scale = step.first;
            control->map_center = step.second;
        }
        control->map_animations.clear();
    }
    value ctrlmapanimadd_control_array(runtime& runtime, value::cref left, value::cref right)
    {
        queue_map_animation(runtime, as_ctrl(left), right);
        return {};
    }
    value ctrlmapanimcommit_control(runtime& runtime, value::cref right) { commit_map_animations(as_ctrl(right)); return {}; }
    value ctrlmapanimclear_control(runtime& runtime, value::cref right)
    {
        if (auto control = as_ctrl(right)) { control->map_animations.clear(); }
        return {};
    }
    value ctrlmapanimdone_control(runtime& runtime, value::cref right) { return true; }
    value mapanimadd_array(runtime& runtime, value::cref right)
    {
        queue_map_animation(runtime, main_map_ctrl(runtime), right);
        return {};
    }
    value mapanimcommit_(runtime& runtime) { commit_map_animations(main_map_ctrl(runtime)); return {}; }
    value mapanimclear_(runtime& runtime)
    {
        if (auto control = main_map_ctrl(runtime)) { control->map_animations.clear(); }
        return {};
    }
    value mapanimdone_(runtime& runtime) { return true; }

    // ---- main map visibility -------------------------------------------------------------
    value visiblemap_(runtime& runtime) { return storage(runtime).map_visible; }
    value set_map_open(runtime& runtime, bool open, bool forced)
    {
        auto& store = storage(runtime);
        const bool changed = store.map_visible != open;
        store.map_visible = open;
        store.map_forced = open && forced;
        if (!changed) { return true; }
        event_batch batch(runtime);
        batch.scripted_global("mission", "Map", std::vector<value>{ open, store.map_forced });
        return batch.commit(true);
    }
    value openmap_bool(runtime& runtime, value::cref right) { return set_map_open(runtime, right.data<d_boolean, bool>(), false); }
    value openmap_array(runtime& runtime, value::cref right)
    {
        auto array = get_array(right);
        bool open = false, forced = false;
        if (array->empty() || array->size() > 2) { error_array_size(runtime, 1, 2, array->size()); return false; }
        if (!get_bool(array->at(0), open)) { error_element_type(runtime, 0, t_boolean(), array->at(0).type()); return false; }
        if (array->size() == 2 && !get_bool(array->at(1), forced)) { error_element_type(runtime, 1, t_boolean(), array->at(1).type()); return false; }
        return set_map_open(runtime, open, forced);
    }
    value shownmap_(runtime& runtime) { return storage(runtime).map_shown; }
    value showmap_bool(runtime& runtime, value::cref right) { storage(runtime).map_shown = right.data<d_boolean, bool>(); return {}; }
    value false_(runtime& runtime) { return false; }

    // ---- titles / cut layers -------------------------------------------------------------
    std::string layer_key(value::cref layer)
    {
        if (layer.is<t_string>()) { return "s:" + lower(layer.data<d_string, std::string>()); }
        int number = 0;
        get_int(layer, number);
        return "n:" + std::to_string(number);
    }
    const std::string default_cut_layer = "n:0";
    const std::string title_layer = "title";

    // Removes the resource shown in a layer, queueing its Unload handlers.
    void clear_layer(runtime& runtime, const std::string& key, event_batch& batch)
    {
        auto& store = storage(runtime);
        auto found = std::find_if(store.layers.begin(), store.layers.end(), [&](const auto& entry) { return entry.first == key; });
        if (found != store.layers.end())
        {
            auto display = found->second;
            store.layers.erase(found);
            close_display(runtime, display, 0, batch);
        }
        store.layer_texts.erase(key);
    }
    // [class, effect, speed, showInMap, drawOverHUD]: shows a resource of
    // RscTitles in a layer. Its display exists (onLoad runs, so scripts can
    // grab it from uiNamespace like in Arma) but is not in allDisplays.
    value show_resource(runtime& runtime, const std::string& key, value::cref right, const char* command)
    {
        auto array = get_array(right);
        std::string name;
        if (array->empty()) { error_array_size(runtime, 1, 5, 0); return {}; }
        if (!get_string(array->at(0), name)) { error_element_type(runtime, 0, t_string(), array->at(0).type()); return {}; }
        auto cls = cfg_child(runtime, cfg_root_child(runtime, "RscTitles"), name);
        if (!cfg_is_class(runtime, cls))
        {
            runtime.__logmsg(err::WarningMessage(diag(runtime), command, "Resource title " + name + " not found."));
            return {};
        }
        event_batch batch(runtime);
        clear_layer(runtime, key, batch);
        std::vector<ctrl_ptr> created;
        auto display = create_display(runtime, cls, name, nullptr, false, true, created);
        storage(runtime).layers.emplace_back(key, display);
        queue_load_events(batch, created, display);
        return batch.commit({});
    }
    // [text, effect, speed, ...]: plain text in a layer replaces a resource.
    value show_text(runtime& runtime, const std::string& key, value::cref right)
    {
        auto array = get_array(right);
        std::string text;
        if (array->empty()) { error_array_size(runtime, 2, 0); return {}; }
        if (!array->at(0).is<t_string>() && !array->at(0).is<t_text>()) { error_element_type(runtime, 0, t_string(), array->at(0).type()); return {}; }
        event_batch batch(runtime);
        clear_layer(runtime, key, batch);
        storage(runtime).layer_texts[key] = array->at(0).data()->to_string();
        return batch.commit({});
    }
    value fade_layer(runtime& runtime, const std::string& key)
    {
        // Fades complete immediately: the resource is removed now.
        event_batch batch(runtime);
        clear_layer(runtime, key, batch);
        return batch.commit({});
    }
    value cutrsc_array(runtime& runtime, value::cref right) { return show_resource(runtime, default_cut_layer, right, "cutRsc"); }
    value cutrsc_layer_array(runtime& runtime, value::cref left, value::cref right) { return show_resource(runtime, layer_key(left), right, "cutRsc"); }
    value titlersc_array(runtime& runtime, value::cref right) { return show_resource(runtime, title_layer, right, "titleRsc"); }
    value cuttext_array(runtime& runtime, value::cref right) { return show_text(runtime, default_cut_layer, right); }
    value cuttext_layer_array(runtime& runtime, value::cref left, value::cref right) { return show_text(runtime, layer_key(left), right); }
    value titletext_array(runtime& runtime, value::cref right) { return show_text(runtime, title_layer, right); }
    value cutobj_array(runtime& runtime, value::cref right) { return fade_layer(runtime, default_cut_layer); }
    value cutobj_layer_array(runtime& runtime, value::cref left, value::cref right) { return fade_layer(runtime, layer_key(left)); }
    value titleobj_array(runtime& runtime, value::cref right) { return fade_layer(runtime, title_layer); }
    value cutfadeout_scalar(runtime& runtime, value::cref right) { return fade_layer(runtime, default_cut_layer); }
    value cutfadeout_layer_scalar(runtime& runtime, value::cref left, value::cref right) { return fade_layer(runtime, layer_key(left)); }
    value titlefadeout_scalar(runtime& runtime, value::cref right) { return fade_layer(runtime, title_layer); }

    // ---- loading screen ------------------------------------------------------------------
    value startloadingscreen_array(runtime& runtime, value::cref right)
    {
        auto array = get_array(right);
        auto& store = storage(runtime);
        store.loading_screen = true;
        store.loading_progress = 0.0f;
        store.loading_text.clear();
        if (!array->empty()) { get_string(array->at(0), store.loading_text); }
        return {};
    }
    value endloadingscreen_(runtime& runtime)
    {
        auto& store = storage(runtime);
        store.loading_screen = false;
        store.loading_progress = 0.0f;
        return {};
    }
    value progressloadingscreen_scalar(runtime& runtime, value::cref right)
    {
        storage(runtime).loading_progress = std::clamp(right.data<d_scalar, float>(), 0.0f, 1.0f);
        return {};
    }

    // ---- no-ops ----------------------------------------------------------------------------
    value nothing_unary(runtime& runtime, value::cref right) { return {}; }
    value nothing_binary(runtime& runtime, value::cref left, value::cref right) { return {}; }
    value camusenvg_bool(runtime& runtime, value::cref right) { storage(runtime).cam_nvg = right.data<d_boolean, bool>(); return {}; }
    value setcamuseti_bool_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        storage(runtime).cam_ti[static_cast<int>(right.data<d_scalar, float>())] = left.data<d_boolean, bool>();
        return {};
    }
    value actionkeys_string(runtime& runtime, value::cref right) { return std::vector<value>{}; }
    value inputaction_string(runtime& runtime, value::cref right) { return 0.0f; }
    value disableuserinput_bool(runtime& runtime, value::cref right) { storage(runtime).user_input_disabled = right.data<d_boolean, bool>(); return {}; }
    value userinputdisabled_(runtime& runtime) { return storage(runtime).user_input_disabled; }
    value inputmouse_scalar(runtime& runtime, value::cref right) { return 0.0f; }

    // ---- hints and grid references ---------------------------------------------------------
    value hintsilent_string(runtime& runtime, value::cref right)
    {
        runtime.__logmsg(err::InfoMessage(runtime.context_active().current_frame().diag_info_from_position(), "HINT", right.data<d_string, std::string>()));
        return {};
    }
    value hintsilent_text(runtime& runtime, value::cref right)
    {
        runtime.__logmsg(err::InfoMessage(runtime.context_active().current_frame().diag_info_from_position(), "HINT", right.data<d_text, std::string>()));
        return {};
    }
    value hintc_string_any(runtime& runtime, value::cref left, value::cref right)
    {
        std::string body;
        if (right.is<t_string>()) { body = right.data<d_string, std::string>(); }
        else if (right.is<t_text>()) { body = right.data<d_text, std::string>(); }
        else
        {
            for (auto& line : *right.data<d_array>())
            {
                if (!body.empty()) { body += "\n"; }
                body += line.is<t_string>() ? line.data<d_string, std::string>() : line.is<t_text>() ? line.data<d_text, std::string>() : line.to_string_sqf();
            }
        }
        runtime.__logmsg(err::InfoMessage(runtime.context_active().current_frame().diag_info_from_position(), "HINTC", left.data<d_string, std::string>() + ": " + body));
        return {};
    }
    value mapgridposition_any(runtime& runtime, value::cref right)
    {
        // Arma's default 6-digit grid: 100 m squares counted east and north
        // from the south-west corner of the terrain.
        float x = 0, y = 0;
        if (!world_position(right, x, y))
        {
            if (right.is<t_array>()) { error_array_size(runtime, 2, 3, right.data<d_array>()->size()); }
            return "";
        }
        auto part = [](float coordinate) {
            int square = static_cast<int>(std::floor(coordinate / 100.0f));
            square = std::clamp(square, 0, 999);
            std::string digits = std::to_string(square);
            return std::string(3 - digits.size(), '0') + digits;
        };
        return part(x) + part(y);
    }
}

void sqf::operators::ui::ops_ui_misc(::sqf::runtime::runtime& runtime)
{
    using namespace sqf::runtime::sqfop;
    const std::string no_render = " Nothing is rendered in this headless engine, so this is a no-op.";
    const std::string screen = "The headless screen is a fixed 1920x1080 (16:9) display at Arma's default \"Normal\" interface size (uiScale 0.7), so the 4:3 safe area [0,0,1,1] is centred: safeZoneX + safeZoneW / 2 == 0.5 and safeZoneY + safeZoneH / 2 == 0.5.";

    runtime.register_sqfop(nular("safeZoneX", "Returns the left edge of the screen. " + screen, safezonex_));
    runtime.register_sqfop(nular("safeZoneY", "Returns the top edge of the screen. " + screen, safezoney_));
    runtime.register_sqfop(nular("safeZoneW", "Returns the screen width. " + screen, safezonew_));
    runtime.register_sqfop(nular("safeZoneH", "Returns the screen height. " + screen, safezoneh_));
    runtime.register_sqfop(nular("safeZoneXAbs", "Returns the left edge of all screens; a single screen here, so equal to safeZoneX.", safezonex_));
    runtime.register_sqfop(nular("safeZoneWAbs", "Returns the width of all screens; a single screen here, so equal to safeZoneW.", safezonew_));
    runtime.register_sqfop(nular("pixelW", "Returns the width of one screen pixel (safeZoneW / 1920).", pixelw_));
    runtime.register_sqfop(nular("pixelH", "Returns the height of one screen pixel (safeZoneH / 1080).", pixelh_));
    runtime.register_sqfop(nular("getResolution", "Returns [width, height, viewPortWidth, viewPortHeight, aspectRatio, uiScale] of the fixed headless screen: [1920, 1080, 1920, 1080, 1.77778, 0.7].", getresolution_));
    runtime.register_sqfop(nular("getMousePosition", "Returns the mouse position. There is no mouse in this headless engine, it rests at the screen centre [0.5, 0.5].", getmouseposition_));
    runtime.register_sqfop(unary("setMousePosition", t_array(), "Moves the mouse to a screen position [x, y] (0..1 of the screen); getMousePosition returns it afterwards.", setmouseposition_array));
    runtime.register_sqfop(binary(4, "ctrlSetMousePosition", t_control(), t_array(), "Moves the mouse to a position [x, y] relative to the control's rectangle (0..1 of its width and height); getMousePosition returns the resulting screen position.", ctrlsetmouseposition_control_array));
    runtime.register_sqfop(unary("positionCameraToWorld", t_array(), "Converts a camera-space position [x, y (up), z (forward)] to a world AGL position. The headless camera rests at [0, 0, 0] facing north, so this returns [x, z, y].", positioncameratoworld_array));
    runtime.register_sqfop(unary("worldToScreen", t_array(), "Returns the screen position of a world position, or [] when it is not on screen. There is no camera view in this headless engine, so nothing is ever on screen and this returns [].", worldtoscreen_array));
    runtime.register_sqfop(unary("screenToWorld", t_array(), "Returns the world position under a screen position. There is no camera view in this headless engine, so this returns [0, 0, 0].", screentoworld_array));

    runtime.register_sqfop(binary(4, "ctrlMapWorldToScreen", t_control(), t_array(), "Converts a world position to a screen position of the map control. The view is the map centre (ctrlMapAnimAdd) and scale: the control height shows scale * worldSize metres.", map_world_to_screen));
    runtime.register_sqfop(binary(4, "posWorldToScreen", t_control(), t_array(), "Alias of ctrlMapWorldToScreen.", map_world_to_screen));
    runtime.register_sqfop(binary(4, "ctrlMapScreenToWorld", t_control(), t_array(), "Converts a screen position of the map control to a world position [x, y]; inverse of ctrlMapWorldToScreen.", ctrlmapscreentoworld_control_array));
    runtime.register_sqfop(binary(4, "posScreenToWorld", t_control(), t_array(), "Converts a screen position of the map control to a world position [x, y, 0].", posscreentoworld_control_array));
    runtime.register_sqfop(unary("ctrlMapScale", t_control(), "Returns the scale of the map control (config scaleDefault, 1 otherwise; 1 shows the whole world height).", ctrlmapscale_control));
    runtime.register_sqfop(binary(4, "ctrlMapAnimAdd", t_control(), t_array(), "Queues a map view change [time, zoom, position]; applied by ctrlMapAnimCommit.", ctrlmapanimadd_control_array));
    runtime.register_sqfop(unary("ctrlMapAnimCommit", t_control(), "Applies the queued map view changes. Nothing animates in this headless engine, so the last one is applied immediately.", ctrlmapanimcommit_control));
    runtime.register_sqfop(unary("ctrlMapAnimClear", t_control(), "Drops the queued map view changes.", ctrlmapanimclear_control));
    runtime.register_sqfop(unary("ctrlMapAnimDone", t_control(), "Always true: map animations complete immediately in this headless engine.", ctrlmapanimdone_control));
    runtime.register_sqfop(unary("mapAnimAdd", t_array(), "Queues a view change [time, zoom, position] of the main map (display 12, control 51).", mapanimadd_array));
    runtime.register_sqfop(nular("mapAnimCommit", "Applies the queued main map view changes immediately.", mapanimcommit_));
    runtime.register_sqfop(nular("mapAnimClear", "Drops the queued main map view changes.", mapanimclear_));
    runtime.register_sqfop(nular("mapAnimDone", "Always true: map animations complete immediately in this headless engine.", mapanimdone_));

    runtime.register_sqfop(nular("visibleMap", "Returns whether the main map is open (openMap).", visiblemap_));
    runtime.register_sqfop(unary("openMap", t_boolean(), "Opens or closes the main map and returns true. Fires the \"Map\" mission event handlers when the state changes.", openmap_bool));
    runtime.register_sqfop(unary("openMap", t_array(), "Opens or closes the main map, [show, forced], and returns true.", openmap_array));
    runtime.register_sqfop(nular("shownMap", "Returns whether the map is enabled (showMap).", shownmap_));
    runtime.register_sqfop(unary("showMap", t_boolean(), "Enables or disables the map.", showmap_bool));
    runtime.register_sqfop(nular("visibleWatch", "Always false: no watch is shown in this headless engine.", false_));
    runtime.register_sqfop(nular("visibleCompass", "Always false: no compass is shown in this headless engine.", false_));
    runtime.register_sqfop(nular("visibleGPS", "Always false: no GPS is shown in this headless engine.", false_));

    runtime.register_sqfop(unary("cutRsc", t_array(), "Shows an RscTitles resource [class, effect, speed, showInMap, drawOverHUD] in layer 0, replacing what was there. The resource display is created and its onLoad handlers run (nothing is rendered); it is not listed by allDisplays.", cutrsc_array));
    runtime.register_sqfop(binary(4, "cutRsc", t_scalar(), t_array(), "Shows an RscTitles resource in the given layer, see the unary variant.", cutrsc_layer_array));
    runtime.register_sqfop(binary(4, "cutRsc", t_string(), t_array(), "Shows an RscTitles resource in the named layer, see the unary variant.", cutrsc_layer_array));
    runtime.register_sqfop(unary("titleRsc", t_array(), "Shows an RscTitles resource in the title layer, see cutRsc.", titlersc_array));
    runtime.register_sqfop(unary("cutText", t_array(), "Shows text [text, effect, speed, ...] in layer 0, replacing a resource there." + no_render, cuttext_array));
    runtime.register_sqfop(binary(4, "cutText", t_scalar(), t_array(), "Shows text in the given layer." + no_render, cuttext_layer_array));
    runtime.register_sqfop(binary(4, "cutText", t_string(), t_array(), "Shows text in the named layer." + no_render, cuttext_layer_array));
    runtime.register_sqfop(unary("titleText", t_array(), "Shows text [text, effect, speed, ...] in the title layer." + no_render, titletext_array));
    runtime.register_sqfop(unary("cutObj", t_array(), "Shows an object resource in layer 0, replacing a resource there." + no_render, cutobj_array));
    runtime.register_sqfop(binary(4, "cutObj", t_scalar(), t_array(), "Shows an object resource in the given layer." + no_render, cutobj_layer_array));
    runtime.register_sqfop(binary(4, "cutObj", t_string(), t_array(), "Shows an object resource in the named layer." + no_render, cutobj_layer_array));
    runtime.register_sqfop(unary("titleObj", t_array(), "Shows an object resource in the title layer." + no_render, titleobj_array));
    runtime.register_sqfop(unary("cutFadeOut", t_scalar(), "Fades out layer 0. Fades complete immediately: the resource is removed and its Unload handlers run.", cutfadeout_scalar));
    runtime.register_sqfop(binary(4, "cutFadeOut", t_scalar(), t_scalar(), "Fades out the given layer, see the unary variant.", cutfadeout_layer_scalar));
    runtime.register_sqfop(binary(4, "cutFadeOut", t_string(), t_scalar(), "Fades out the named layer, see the unary variant.", cutfadeout_layer_scalar));
    runtime.register_sqfop(unary("titleFadeOut", t_scalar(), "Fades out the title layer immediately.", titlefadeout_scalar));

    runtime.register_sqfop(unary("startLoadingScreen", t_array(), "Starts the loading screen [text, resource]." + no_render, startloadingscreen_array));
    runtime.register_sqfop(nular("endLoadingScreen", "Ends the loading screen." + no_render, endloadingscreen_));
    runtime.register_sqfop(unary("progressLoadingScreen", t_scalar(), "Sets the loading screen progress (0..1)." + no_render, progressloadingscreen_scalar));

    for (auto name : { "drawIcon", "drawLine", "drawEllipse", "drawArrow", "drawRectangle", "drawPolygon", "drawTriangle", "drawLink" })
    {
        runtime.register_sqfop(binary(4, name, t_control(), t_array(), "Draws on a map control (call it from its Draw event)." + no_render, nothing_binary));
    }
    runtime.register_sqfop(binary(4, "drawLocation", t_control(), t_location(), "Draws a location on a map control." + no_render, nothing_binary));
    for (auto name : { "drawLine3D", "drawIcon3D", "drawLaser" })
    {
        runtime.register_sqfop(unary(name, t_array(), "Draws in the 3D scene (call it from a Draw3D event)." + no_render, nothing_unary));
    }

    runtime.register_sqfop(unary("playSound", t_string(), "Plays a CfgSounds sound." + std::string(" No audio is played in this headless engine, so this is a no-op."), nothing_unary));
    runtime.register_sqfop(unary("playSound", t_array(), "Plays a CfgSounds sound, [name, isSpeech, offset]. No audio is played in this headless engine, so this is a no-op.", nothing_unary));
    runtime.register_sqfop(unary("playSound3D", t_array(), "Plays a sound file at a position, [path, source, isInside, position, volume, pitch, distance, offset, local]. No audio is played in this headless engine, so this is a no-op.", nothing_unary));

    runtime.register_sqfop(binary(4, "cameraEffect", t_object(), t_array(), "Switches the view to the camera, [effect, position]." + no_render, nothing_binary));
    runtime.register_sqfop(unary("camDestroy", t_object(), "Destroys a camera object. No cameras are simulated in this headless engine, so this is a no-op.", nothing_unary));
    runtime.register_sqfop(unary("camUseNVG", t_boolean(), "Toggles night vision of the camera view." + no_render, camusenvg_bool));
    runtime.register_sqfop(binary(4, "setCamUseTI", t_boolean(), t_scalar(), "Toggles a thermal imaging mode of the camera view, enable setCamUseTI mode." + no_render, setcamuseti_bool_scalar));

    runtime.register_sqfop(unary("actionKeys", t_string(), "Returns the keys bound to a user action. No key bindings exist in this headless engine, so this returns [].", actionkeys_string));
    runtime.register_sqfop(unary("inputAction", t_string(), "Returns the state of a user action. There is no input device in this headless engine, so this returns 0 (not pressed).", inputaction_string));
    runtime.register_sqfop(unary("disableUserInput", t_boolean(), "Disables or enables user input (state only: there is no user input in this headless engine).", disableuserinput_bool));
    runtime.register_sqfop(unary("inputMouse", t_scalar(), "Returns the state of a mouse button. There is no mouse in this headless engine, so this returns 0 (released).", inputmouse_scalar));
    runtime.register_sqfop(nular("isGamePaused", "Returns whether the game is paused. A headless simulation never pauses, so this returns false.", false_));
    runtime.register_sqfop(unary("hintSilent", t_string(), "Shows a hint without sound; logged like hint.", hintsilent_string));
    runtime.register_sqfop(unary("hintSilent", t_text(), "Shows a hint without sound; logged like hint.", hintsilent_text));
    runtime.register_sqfop(binary(4, "hintC", t_string(), t_string(), "Shows a modal hint, title hintC text; logged as HINTC (there is nobody to dismiss it, so it does not block).", hintc_string_any));
    runtime.register_sqfop(binary(4, "hintC", t_string(), t_text(), "Shows a modal hint, title hintC text; logged as HINTC.", hintc_string_any));
    runtime.register_sqfop(binary(4, "hintC", t_string(), t_array(), "Shows a modal hint, title hintC [lines]; logged as HINTC with the lines joined.", hintc_string_any));
    runtime.register_sqfop(unary("mapGridPosition", t_object(), "Returns the 6-digit grid reference of an object: 100 m squares counted east and north from the terrain's south-west corner (Arma's default grid), e.g. [1234, 5678] -> \"012056\". Returns \"\" for objNull.", mapgridposition_any));
    runtime.register_sqfop(unary("mapGridPosition", t_array(), "Returns the 6-digit grid reference of a position [x, y(, z)], see the OBJECT variant.", mapgridposition_any));
    runtime.register_sqfop(nular("userInputDisabled", "Returns whether user input was disabled with disableUserInput.", userinputdisabled_));
}
