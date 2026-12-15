#include "ops_ui.h"
#include "ui_common.h"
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
    // ---- handles, lookup -----------------------------------------------------
    value controlnull_(runtime& runtime) { return null_ctrl(); }
    value displaynull_(runtime& runtime) { return null_disp(); }
    value isnull_control(runtime& runtime, value::cref right) { return !as_ctrl(right); }
    value isnull_display(runtime& runtime, value::cref right) { return !as_disp(right); }

    value finddisplay_scalar(runtime& runtime, value::cref right)
    {
        int idd = 0;
        get_int(right, idd);
        auto display = find_display(runtime, idd);
        return display ? wrap(display) : null_disp();
    }
    value finddisplay_string(runtime& runtime, value::cref right)
    {
        auto name = right.data<d_string, std::string>();
        auto& store = storage(runtime);
        for (auto it = store.displays.rbegin(); it != store.displays.rend(); ++it)
        {
            if (iequals((*it)->class_name, name)) { return wrap(*it); }
        }
        return null_disp();
    }
    value alldisplays_(runtime& runtime)
    {
        std::vector<value> result;
        for (auto& display : storage(runtime).displays) { result.push_back(wrap(display)); }
        return result;
    }
    value dialog_(runtime& runtime) { return top_dialog(runtime) != nullptr; }

    value displayctrl_display_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        auto display = as_disp(left);
        int idc = 0;
        if (!display || !get_int(right, idc)) { return null_ctrl(); }
        auto control = find_ctrl(display->controls, idc);
        return control ? wrap(control) : null_ctrl();
    }
    value controlsgroupctrl_control_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        auto group = as_ctrl(left);
        int idc = 0;
        if (!group || !get_int(right, idc)) { return null_ctrl(); }
        auto control = find_ctrl(group->children, idc);
        return control ? wrap(control) : null_ctrl();
    }
    value allcontrols_display(runtime& runtime, value::cref right)
    {
        std::vector<value> result;
        if (auto display = as_disp(right))
        {
            std::vector<ctrl_ptr> controls;
            collect_ctrls(display->controls, controls);
            for (auto& control : controls) { result.push_back(wrap(control)); }
        }
        return result;
    }
    value allcontrols_control(runtime& runtime, value::cref right)
    {
        std::vector<value> result;
        if (auto group = as_ctrl(right))
        {
            std::vector<ctrl_ptr> controls;
            collect_ctrls(group->children, controls);
            for (auto& control : controls) { result.push_back(wrap(control)); }
        }
        return result;
    }
    value ctrlparent_control(runtime& runtime, value::cref right)
    {
        auto display = display_of(as_ctrl(right));
        return display ? wrap(display) : null_disp();
    }
    value ctrlparentcontrolsgroup_control(runtime& runtime, value::cref right)
    {
        auto control = as_ctrl(right);
        auto group = control ? control->group.lock() : ctrl_ptr{};
        return group ? wrap(group) : null_ctrl();
    }
    value displayparent_display(runtime& runtime, value::cref right)
    {
        auto display = as_disp(right);
        auto parent = display ? display->parent.lock() : disp_ptr{};
        return parent ? wrap(parent) : null_disp();
    }
    value displaychild_display(runtime& runtime, value::cref right)
    {
        auto display = as_disp(right);
        if (!display) { return null_disp(); }
        auto& store = storage(runtime);
        for (auto it = store.displays.rbegin(); it != store.displays.rend(); ++it)
        {
            // The main map display only counts as open while the map is shown.
            if ((*it)->idd == main_map_idd && (*it)->builtin && !store.map_visible) { continue; }
            if ((*it)->parent.lock() == display) { return wrap(*it); }
        }
        return null_disp();
    }

    // ---- display creation / closing -----------------------------------------
    sqf::runtime::config display_class(runtime& runtime, const std::string& name, bool& found)
    {
        auto cls = cfg_root_child(runtime, name);
        found = cfg_is_class(runtime, cls);
        // Engine-provided empty display; needs no mission config.
        if (!found && iequals(name, "RscDisplayEmpty")) { found = true; cls = {}; }
        return cls;
    }

    value open_dialog(runtime& runtime, const std::string& name)
    {
        bool found = false;
        auto cls = display_class(runtime, name, found);
        if (!found)
        {
            runtime.__logmsg(err::WarningMessage(diag(runtime), "createDialog", "Resource " + name + " not found."));
            return false;
        }
        std::vector<ctrl_ptr> created;
        auto display = create_display(runtime, cls, name, top_display(runtime), true, false, created);
        event_batch batch(runtime);
        queue_load_events(batch, created, display);
        return batch.commit(true);
    }
    value createdialog_string(runtime& runtime, value::cref right)
    {
        return open_dialog(runtime, right.data<d_string, std::string>());
    }
    value createdialog_array(runtime& runtime, value::cref right)
    {
        auto array = get_array(right);
        std::string name;
        if (array->empty() || !get_string(array->at(0), name))
        {
            if (array->empty()) { error_array_size(runtime, 1, 0); }
            else { error_element_type(runtime, 0, t_string(), array->at(0).type()); }
            return false;
        }
        return open_dialog(runtime, name);
    }
    value createdisplay_display_string(runtime& runtime, value::cref left, value::cref right)
    {
        auto parent = as_disp(left);
        if (!parent) { return null_disp(); }
        auto name = right.data<d_string, std::string>();
        bool found = false;
        auto cls = display_class(runtime, name, found);
        if (!found)
        {
            runtime.__logmsg(err::WarningMessage(diag(runtime), "createDisplay", "Resource " + name + " not found."));
            return null_disp();
        }
        std::vector<ctrl_ptr> created;
        auto display = create_display(runtime, cls, name, parent, false, false, created);
        event_batch batch(runtime);
        queue_load_events(batch, created, display);
        return batch.commit(wrap(display));
    }
    value closedisplay_display_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        auto display = as_disp(left);
        // The mission and main map displays live as long as the mission.
        if (!display || display->builtin) { return {}; }
        int exit_code = 0;
        get_int(right, exit_code);
        event_batch batch(runtime);
        close_display(runtime, display, exit_code, batch);
        return batch.commit({});
    }
    value closedialog_scalar(runtime& runtime, value::cref right)
    {
        auto dialog = top_dialog(runtime);
        if (!dialog) { return {}; }
        int exit_code = 0;
        get_int(right, exit_code);
        event_batch batch(runtime);
        close_display(runtime, dialog, exit_code, batch);
        return batch.commit({});
    }

    // ---- control creation / deletion ----------------------------------------
    value ctrlcreate_display_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto display = as_disp(left);
        auto array = get_array(right);
        if (array->size() < 2 || array->size() > 3)
        {
            error_array_size(runtime, 2, 3, array->size());
            return null_ctrl();
        }
        std::string name;
        int idc = -1;
        if (!get_string(array->at(0), name)) { error_element_type(runtime, 0, t_string(), array->at(0).type()); return null_ctrl(); }
        if (!get_int(array->at(1), idc)) { error_element_type(runtime, 1, t_scalar(), array->at(1).type()); return null_ctrl(); }
        ctrl_ptr group;
        if (array->size() == 3)
        {
            if (!array->at(2).is<t_control>()) { error_element_type(runtime, 2, t_control(), array->at(2).type()); return null_ctrl(); }
            group = as_ctrl(array->at(2));
            if (!group) { return null_ctrl(); }
            if (display_of(group) != display) { return null_ctrl(); }
        }
        if (!display) { return null_ctrl(); }
        auto cls = cfg_root_child(runtime, name);
        if (!cfg_is_class(runtime, cls))
        {
            bool known = false;
            guess_control_type(runtime, {}, name, known);
            if (!known)
            {
                runtime.__logmsg(err::WarningMessage(diag(runtime), "ctrlCreate",
                    "Control class " + name + " not found in config, creating a bare control (no UI config is loaded for it)."));
            }
            cls = {};
        }
        std::vector<ctrl_ptr> created;
        auto control = create_control(runtime, display, group, cls, name, idc, created);
        event_batch batch(runtime);
        queue_load_events(batch, created, nullptr);
        return batch.commit(wrap(control));
    }
    value ctrldelete_control(runtime& runtime, value::cref right)
    {
        return delete_control(as_ctrl(right));
    }

    // ---- basic properties ------------------------------------------------------
    value ctrlidc_control(runtime& runtime, value::cref right) { auto c = as_ctrl(right); return c ? c->idc : -1; }
    value ctrlidd_display(runtime& runtime, value::cref right) { auto d = as_disp(right); return d ? d->idd : -1; }
    value ctrltype_control(runtime& runtime, value::cref right) { auto c = as_ctrl(right); return c ? c->type : -1; }
    value ctrlstyle_control(runtime& runtime, value::cref right) { auto c = as_ctrl(right); return c ? c->style : -1; }
    value ctrlclassname_control(runtime& runtime, value::cref right) { auto c = as_ctrl(right); return c ? c->class_name : std::string(); }

    value ctrltext_impl(runtime& runtime, const ctrl_ptr& control) { return control ? control->text : std::string(); }
    value ctrlsettext_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return {}; }
        std::string text;
        if (!get_string(right, text)) { runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_string(), right.type())); return {}; }
        control->text = text;
        control->structured_text.reset();
        return {};
    }
    value ctrlsetstructuredtext_control_text(runtime& runtime, value::cref left, value::cref right)
    {
        auto control = as_ctrl(left);
        if (!control) { return {}; }
        control->structured_text = right.data<d_text, std::string>();
        return {};
    }
    value ctrltooltip_control(runtime& runtime, value::cref right) { auto c = as_ctrl(right); return c ? c->tooltip : std::string(); }
    value ctrlsettooltip_control_string(runtime& runtime, value::cref left, value::cref right)
    {
        if (auto control = as_ctrl(left)) { control->tooltip = right.data<d_string, std::string>(); }
        return {};
    }

    // ---- position / fade / scale ---------------------------------------------
    value ctrlposition_control(runtime& runtime, value::cref right)
    {
        auto control = as_ctrl(right);
        return control ? rect_value(control->position_committed) : rect_value({ 0.0f, 0.0f, 0.0f, 0.0f });
    }
    value ctrlsetposition_control_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto control = as_ctrl(left);
        auto array = get_array(right);
        if (array->size() < 2 || array->size() > 4)
        {
            error_array_size(runtime, 2, 4, array->size());
            return {};
        }
        ui_rect rect = control ? control->position : ui_rect{};
        for (size_t i = 0; i < array->size(); ++i)
        {
            if (!get_number(array->at(i), rect[i])) { error_element_type(runtime, i, t_scalar(), array->at(i).type()); return {}; }
        }
        if (control) { control->position = rect; }
        return {};
    }
    template<size_t Index>
    value ctrlsetposition_component(runtime& runtime, value::cref left, value::cref right)
    {
        if (auto control = as_ctrl(left)) { control->position[Index] = right.data<d_scalar, float>(); }
        return {};
    }
    template<size_t Index>
    value ctrlposition_component(runtime& runtime, value::cref right)
    {
        auto control = as_ctrl(right);
        return control ? control->position_committed[Index] : 0.0f;
    }
    value ctrlcommit_control_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        // Nothing animates headless: any commit time completes immediately.
        if (auto control = as_ctrl(left))
        {
            control->position_committed = control->position;
            control->fade_committed = control->fade;
            control->scale_committed = control->scale;
        }
        return {};
    }
    value ctrlcommitted_control(runtime& runtime, value::cref right) { return true; }
    value ctrlfade_control(runtime& runtime, value::cref right) { auto c = as_ctrl(right); return c ? c->fade_committed : 0.0f; }
    value ctrlsetfade_control_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        if (auto control = as_ctrl(left)) { control->fade = std::clamp(right.data<d_scalar, float>(), 0.0f, 1.0f); }
        return {};
    }
    value ctrlscale_control(runtime& runtime, value::cref right) { auto c = as_ctrl(right); return c ? c->scale_committed : 1.0f; }
    value ctrlsetscale_control_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        if (auto control = as_ctrl(left)) { control->scale = right.data<d_scalar, float>(); }
        return {};
    }

    // ---- 3D (CT_OBJECT*) controls ----------------------------------------------
    // The model and its scale: what ctrlSetModel/ctrlSetModelScale set (at
    // once, there is nothing to commit), else the control's config model
    // and, for the 3D types (CT_OBJECT, CT_OBJECT_ZOOM, CT_OBJECT_CONTAINER,
    // CT_OBJECT_CONT_ANIM), its config scale. Nothing is rendered.
    bool is_object_control(const ctrl_ptr& control) { return control->type >= 80 && control->type <= 83; }
    value ctrlmodel_control(runtime& runtime, value::cref right)
    {
        auto control = as_ctrl(right);
        if (!control) { return ""; }
        if (auto it = control->extra.find("model"); it != control->extra.end()) { return it->second; }
        std::string model;
        if (is_object_control(control) && !control->config.is_null() && cfg_string(runtime, control->config, "model", model)) { return model; }
        return "";
    }
    value ctrlsetmodel_control_string(runtime& runtime, value::cref left, value::cref right)
    {
        if (auto control = as_ctrl(left)) { control->extra["model"] = right.data<d_string, std::string>(); }
        return {};
    }
    value ctrlmodelscale_control(runtime& runtime, value::cref right)
    {
        auto control = as_ctrl(right);
        if (!control) { return 1.0f; }
        if (auto it = control->extra.find("modelScale"); it != control->extra.end()) { return it->second; }
        float scale = 1.0f;
        if (is_object_control(control) && !control->config.is_null() && cfg_number(runtime, control->config, "scale", scale)) { return scale; }
        return 1.0f;
    }
    value ctrlsetmodelscale_control_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        if (auto control = as_ctrl(left)) { control->extra["modelScale"] = right.data<d_scalar, float>(); }
        return {};
    }

    // ---- shown / enabled / focus ---------------------------------------------
    value ctrlshown_impl(runtime& runtime, const ctrl_ptr& control) { return control ? control->shown : false; }
    value ctrlshow_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        bool flag = false;
        if (!get_bool(right, flag)) { if (control) { runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_boolean(), right.type())); } return {}; }
        if (control) { control->shown = flag; }
        return {};
    }
    value ctrlenabled_impl(runtime& runtime, const ctrl_ptr& control) { return control ? control->enabled : false; }
    value ctrlenable_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        bool flag = false;
        if (!get_bool(right, flag)) { if (control) { runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_boolean(), right.type())); } return {}; }
        if (control) { control->enabled = flag; }
        return {};
    }
    value ctrlsetfocus_control(runtime& runtime, value::cref right)
    {
        auto control = as_ctrl(right);
        if (auto display = display_of(control)) { display->focus = control; }
        return {};
    }
    value focusedctrl_display(runtime& runtime, value::cref right)
    {
        auto display = as_disp(right);
        auto focus = display ? display->focus.lock() : ctrl_ptr{};
        return focus ? wrap(focus) : null_ctrl();
    }

    // ---- colours / fonts -----------------------------------------------------
    template<ui_color ui_control::* Member>
    value ctrlsetcolor_control_array(runtime& runtime, value::cref left, value::cref right)
    {
        ui_color color{};
        if (!get_color(runtime, right, color)) { return {}; }
        if (auto control = as_ctrl(left)) { (*control).*Member = color; }
        return {};
    }
    template<ui_color ui_control::* Member>
    value ctrlcolor_control(runtime& runtime, value::cref right)
    {
        auto control = as_ctrl(right);
        return control ? color_value((*control).*Member) : color_value({ 0.0f, 0.0f, 0.0f, 0.0f });
    }
    // Colour setters without a getter in Arma: validated and remembered.
    value ctrlsetcosmeticcolor_control_array(runtime& runtime, value::cref left, value::cref right)
    {
        ui_color color{};
        if (!get_color(runtime, right, color)) { return {}; }
        return {};
    }
    value ctrlsetfont_control_string(runtime& runtime, value::cref left, value::cref right)
    {
        if (auto control = as_ctrl(left)) { control->font = right.data<d_string, std::string>(); }
        return {};
    }
    value ctrlsetfontheight_control_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        if (auto control = as_ctrl(left)) { control->font_height = right.data<d_scalar, float>(); }
        return {};
    }
    value ctrlfontheight_control(runtime& runtime, value::cref right) { auto c = as_ctrl(right); return c ? c->font_height : 0.0f; }

    // ---- text metrics ----------------------------------------------------------
    // No fonts are loaded, so text is measured with a fixed average glyph
    // width of half the font height, wrapped at the control width.
    std::vector<std::string> text_lines(const ctrl_ptr& control)
    {
        std::string content;
        if (control->structured_text.has_value())
        {
            const auto& source = *control->structured_text;
            for (size_t i = 0; i < source.size(); ++i)
            {
                if (source[i] == '<')
                {
                    auto end = source.find('>', i);
                    if (end == std::string::npos) { content += source.substr(i); break; }
                    auto tag = lower(source.substr(i + 1, end - i - 1));
                    if (tag.rfind("br", 0) == 0) { content += '\n'; }
                    i = end;
                }
                else if (source.compare(i, 5, "&amp;") == 0) { content += '&'; i += 4; }
                else if (source.compare(i, 4, "&lt;") == 0) { content += '<'; i += 3; }
                else if (source.compare(i, 4, "&gt;") == 0) { content += '>'; i += 3; }
                else { content += source[i]; }
            }
        }
        else
        {
            content = control->text;
        }
        std::vector<std::string> lines;
        if (content.empty()) { return lines; }
        size_t start = 0;
        while (true)
        {
            auto end = content.find('\n', start);
            lines.push_back(content.substr(start, end == std::string::npos ? std::string::npos : end - start));
            if (end == std::string::npos) { break; }
            start = end + 1;
        }
        return lines;
    }
    float glyph_width(const ctrl_ptr& control) { return control->font_height * 0.5f; }

    value ctrltextheight_control(runtime& runtime, value::cref right)
    {
        auto control = as_ctrl(right);
        if (!control) { return 0.0f; }
        float rows = 0;
        const float width = control->position_committed[2];
        for (auto& line : text_lines(control))
        {
            const float line_width = static_cast<float>(line.size()) * glyph_width(control);
            rows += width > 0 ? std::max(1.0f, std::ceil(line_width / width)) : 1.0f;
        }
        return rows * control->font_height;
    }
    value ctrltextwidth_control(runtime& runtime, value::cref right)
    {
        auto control = as_ctrl(right);
        if (!control) { return 0.0f; }
        size_t longest = 0;
        for (auto& line : text_lines(control)) { longest = std::max(longest, line.size()); }
        return static_cast<float>(longest) * glyph_width(control);
    }

    // ---- actions -----------------------------------------------------------------
    value buttonaction_impl(runtime& runtime, const ctrl_ptr& control) { return control ? control->action : std::string(); }
    value buttonsetaction_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        std::string code;
        if (!get_string(right, code)) { if (control) { runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_string(), right.type())); } return {}; }
        if (control) { control->action = code; control->has_action = true; }
        return {};
    }
    value ctrlactivate_control(runtime& runtime, value::cref right)
    {
        // The headless stand-in for a click: fires ButtonClick (config
        // onButtonClick, ctrlAddEventHandler handlers) and runs the
        // button's action, like activating it in Arma does.
        auto control = as_ctrl(right);
        if (!control || !control->enabled) { return {}; }
        event_batch batch(runtime);
        batch.control_event(control, "ButtonClick", std::vector<value>{ wrap(control) });
        if (control->has_action) { batch.code_string(control->action, std::vector<value>{ wrap(control) }, "action"); }
        return batch.commit({});
    }

    // ---- variables -----------------------------------------------------------------
    std::shared_ptr<value_scope> scope_of(value::cref val)
    {
        if (auto control = as_ctrl(val)) { return control; }
        if (auto display = as_disp(val)) { return display; }
        return {};
    }
    value getvariable_ui_string(runtime& runtime, value::cref left, value::cref right)
    {
        auto scope = scope_of(left);
        if (!scope) { return {}; }
        auto found = scope->try_get(right.data<d_string, std::string>());
        return found.has_value() ? *found : value{};
    }
    value getvariable_ui_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto array = get_array(right);
        if (array->size() != 2)
        {
            error_array_size(runtime, 2, array->size());
            return {};
        }
        std::string name;
        if (!get_string(array->at(0), name)) { error_element_type(runtime, 0, t_string(), array->at(0).type()); return {}; }
        auto scope = scope_of(left);
        if (!scope) { return array->at(1); }
        auto found = scope->try_get(name);
        return found.has_value() && !found->empty() ? *found : array->at(1);
    }
    value setvariable_ui_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto array = get_array(right);
        if (array->size() != 2 && array->size() != 3)
        {
            error_array_size(runtime, 2, 3, array->size());
            return {};
        }
        std::string name;
        if (!get_string(array->at(0), name)) { error_element_type(runtime, 0, t_string(), array->at(0).type()); return {}; }
        if (auto scope = scope_of(left)) { scope->at(name) = array->at(1); }
        return {};
    }
    value allvariables_ui(runtime& runtime, value::cref right)
    {
        std::vector<value> names;
        if (auto scope = scope_of(right))
        {
            for (auto& entry : *scope) { if (!entry.second.empty()) { names.push_back(entry.first); } }
        }
        return names;
    }
}

void sqf::operators::ops_ui(::sqf::runtime::runtime& runtime)
{
    using namespace sqf::runtime::sqfop;

    runtime.register_sqfop(nular("controlNull", "A non-existent control. To compare non-existent controls use isNull or isEqualTo.", controlnull_));
    runtime.register_sqfop(nular("displayNull", "A non-existent display. To compare non-existent displays use isNull or isEqualTo.", displaynull_));
    runtime.register_sqfop(unary("isNull", t_control(), "Checks whether the control is null (never existed, deleted or its display was closed).", isnull_control));
    runtime.register_sqfop(unary("isNull", t_display(), "Checks whether the display is null (never existed or was closed).", isnull_display));

    runtime.register_sqfop(unary("findDisplay", t_scalar(), "Finds a display by its IDD. The mission display (46) and the main map display (12) always exist in this headless engine; others exist once created with createDisplay/createDialog. Returns displayNull if not found.", finddisplay_scalar));
    runtime.register_sqfop(unary("findDisplay", t_string(), "Finds a display by its config class name. Returns displayNull if not found.", finddisplay_string));
    runtime.register_sqfop(nular("allDisplays", "Returns all open displays, in creation order (cutRsc/titleRsc resources are not included).", alldisplays_));
    runtime.register_sqfop(nular("dialog", "Returns true if a dialog created with createDialog is open.", dialog_));
    runtime.register_sqfop(binary(4, "displayCtrl", t_display(), t_scalar(), "Returns the control with the given IDC from the display, including controls nested in controls groups. Returns controlNull if not found.", displayctrl_display_scalar));
    runtime.register_sqfop(binary(4, "controlsGroupCtrl", t_control(), t_scalar(), "Returns the control with the given IDC from the controls group. Returns controlNull if not found.", controlsgroupctrl_control_scalar));
    runtime.register_sqfop(unary("allControls", t_display(), "Returns all controls of the display (nested controls group content included), in creation order.", allcontrols_display));
    runtime.register_sqfop(unary("allControls", t_control(), "Returns all controls inside the controls group, in creation order.", allcontrols_control));
    runtime.register_sqfop(unary("ctrlParent", t_control(), "Returns the display the control belongs to, or displayNull.", ctrlparent_control));
    runtime.register_sqfop(unary("ctrlParentControlsGroup", t_control(), "Returns the controls group the control is in, or controlNull.", ctrlparentcontrolsgroup_control));
    runtime.register_sqfop(unary("displayParent", t_display(), "Returns the parent display, or displayNull.", displayparent_display));
    runtime.register_sqfop(unary("displayChild", t_display(), "Returns the most recently created child display, or displayNull. The main map display (12) is a child of display 46 only while the map is open.", displaychild_display));

    runtime.register_sqfop(unary("createDialog", t_string(), "Creates a dialog from the config class (controlsBackground/objects/controls subclasses are instantiated), runs the config onLoad handlers of its controls and of the display, and returns true. Returns false if the class does not exist. Nothing is rendered in this headless engine.", createdialog_string));
    runtime.register_sqfop(unary("createDialog", t_array(), "Creates a dialog from [className, forceOnTop]. See the STRING variant.", createdialog_array));
    runtime.register_sqfop(binary(4, "createDisplay", t_display(), t_string(), "Creates a child display of the given display from the config class and runs the onLoad handlers. Returns displayNull if the class does not exist.", createdisplay_display_string));
    runtime.register_sqfop(binary(4, "closeDisplay", t_display(), t_scalar(), "Closes the display (and its child displays) with the given exit code, firing Unload (config onUnload and displayAddEventHandler handlers, then the controls' Unload). The mission (46) and main map (12) displays cannot be closed.", closedisplay_display_scalar));
    runtime.register_sqfop(unary("closeDialog", t_scalar(), "Closes the topmost dialog with the given exit code, firing its Unload handlers.", closedialog_scalar));

    runtime.register_sqfop(binary(4, "ctrlCreate", t_display(), t_array(), "Creates a control on the display from [className, idc] or [className, idc, controlsGroup]. Config properties (type, style, text, x/y/w/h, colours, ...) and nested controls of a controls group class are applied, then onLoad handlers run. A class missing from config gives a bare control (engine Rsc* base classes get their usual type).", ctrlcreate_display_array));
    runtime.register_sqfop(unary("ctrlDelete", t_control(), "Deletes the control. Returns true if it was deleted.", ctrldelete_control));

    runtime.register_sqfop(unary("ctrlIDC", t_control(), "Returns the IDC of the control, -1 for controlNull.", ctrlidc_control));
    runtime.register_sqfop(unary("ctrlIDD", t_display(), "Returns the IDD of the display, -1 for displayNull.", ctrlidd_display));
    runtime.register_sqfop(unary("ctrlType", t_control(), "Returns the control type (CT_* number), -1 for controlNull.", ctrltype_control));
    runtime.register_sqfop(unary("ctrlStyle", t_control(), "Returns the control style, -1 for controlNull.", ctrlstyle_control));
    runtime.register_sqfop(unary("ctrlClassName", t_control(), "Returns the config class name of the control.", ctrlclassname_control));

    runtime.register_sqfop(unary("ctrlText", t_control(), "Returns the text of the control (for picture controls the picture path).", unary_ctrl<ctrltext_impl>));
    runtime.register_sqfop(unary("ctrlText", t_scalar(), "Returns the text of the control with the given IDC in the topmost dialog.", unary_idc<ctrltext_impl>));
    runtime.register_sqfop(binary(4, "ctrlSetText", t_control(), t_string(), "Sets the text of the control.", binary_ctrl<ctrlsettext_impl>));
    runtime.register_sqfop(unary("ctrlSetText", t_array(), "Sets the text of a control of the topmost dialog, [idc, text].", unary_idc_array<ctrlsettext_impl>));
    runtime.register_sqfop(binary(4, "ctrlSetStructuredText", t_control(), t_text(), "Sets the structured text of the control (used by ctrlTextHeight/ctrlTextWidth).", ctrlsetstructuredtext_control_text));
    runtime.register_sqfop(unary("ctrlTooltip", t_control(), "Returns the tooltip of the control.", ctrltooltip_control));
    runtime.register_sqfop(binary(4, "ctrlSetTooltip", t_control(), t_string(), "Sets the tooltip of the control.", ctrlsettooltip_control_string));

    runtime.register_sqfop(unary("ctrlPosition", t_control(), "Returns the committed position [x, y, w, h] of the control (relative to its controls group, if any).", ctrlposition_control));
    runtime.register_sqfop(binary(4, "ctrlSetPosition", t_control(), t_array(), "Sets the pending position [x, y] or [x, y, w, h]; applied by ctrlCommit.", ctrlsetposition_control_array));
    runtime.register_sqfop(binary(4, "ctrlSetPositionX", t_control(), t_scalar(), "Sets the pending x position; applied by ctrlCommit.", ctrlsetposition_component<0>));
    runtime.register_sqfop(binary(4, "ctrlSetPositionY", t_control(), t_scalar(), "Sets the pending y position; applied by ctrlCommit.", ctrlsetposition_component<1>));
    runtime.register_sqfop(binary(4, "ctrlSetPositionW", t_control(), t_scalar(), "Sets the pending width; applied by ctrlCommit.", ctrlsetposition_component<2>));
    runtime.register_sqfop(binary(4, "ctrlSetPositionH", t_control(), t_scalar(), "Sets the pending height; applied by ctrlCommit.", ctrlsetposition_component<3>));
    runtime.register_sqfop(unary("ctrlPositionX", t_control(), "Returns the committed x position.", ctrlposition_component<0>));
    runtime.register_sqfop(unary("ctrlPositionY", t_control(), "Returns the committed y position.", ctrlposition_component<1>));
    runtime.register_sqfop(unary("ctrlPositionW", t_control(), "Returns the committed width.", ctrlposition_component<2>));
    runtime.register_sqfop(unary("ctrlPositionH", t_control(), "Returns the committed height.", ctrlposition_component<3>));
    runtime.register_sqfop(binary(4, "ctrlCommit", t_control(), t_scalar(), "Applies pending position, fade and scale. Nothing animates in this headless engine, so any commit time completes immediately.", ctrlcommit_control_scalar));
    runtime.register_sqfop(unary("ctrlCommitted", t_control(), "Always true: commits complete immediately in this headless engine.", ctrlcommitted_control));
    runtime.register_sqfop(unary("ctrlFade", t_control(), "Returns the committed fade (0 visible .. 1 transparent).", ctrlfade_control));
    runtime.register_sqfop(binary(4, "ctrlSetFade", t_control(), t_scalar(), "Sets the pending fade; applied by ctrlCommit.", ctrlsetfade_control_scalar));
    runtime.register_sqfop(unary("ctrlScale", t_control(), "Returns the committed scale.", ctrlscale_control));
    runtime.register_sqfop(binary(4, "ctrlSetScale", t_control(), t_scalar(), "Sets the pending scale; applied by ctrlCommit.", ctrlsetscale_control_scalar));
    runtime.register_sqfop(unary("ctrlModel", t_control(), "Returns the model of a 3D control: the one ctrlSetModel set, else the config model of a CT_OBJECT* control, else \"\".", ctrlmodel_control));
    runtime.register_sqfop(binary(4, "ctrlSetModel", t_control(), t_string(), "Sets the model (p3d path) of a 3D control, at once. Kept on any control; nothing is rendered in this headless engine.", ctrlsetmodel_control_string));
    runtime.register_sqfop(unary("ctrlModelScale", t_control(), "Returns the model scale of a 3D control: the one ctrlSetModelScale set, else the config scale of a CT_OBJECT* control, else 1.", ctrlmodelscale_control));
    runtime.register_sqfop(binary(4, "ctrlSetModelScale", t_control(), t_scalar(), "Sets the model scale of a 3D control, at once (ctrlCommit is not needed).", ctrlsetmodelscale_control_scalar));

    runtime.register_sqfop(unary("ctrlShown", t_control(), "Returns whether the control is shown (ctrlShow).", unary_ctrl<ctrlshown_impl>));
    runtime.register_sqfop(unary("ctrlVisible", t_scalar(), "Returns whether the control with the given IDC in the topmost dialog is shown.", unary_idc<ctrlshown_impl>));
    runtime.register_sqfop(binary(4, "ctrlShow", t_control(), t_boolean(), "Shows or hides the control.", binary_ctrl<ctrlshow_impl>));
    runtime.register_sqfop(unary("ctrlShow", t_array(), "Shows or hides a control of the topmost dialog, [idc, show].", unary_idc_array<ctrlshow_impl>));
    runtime.register_sqfop(unary("ctrlEnabled", t_control(), "Returns whether the control is enabled.", unary_ctrl<ctrlenabled_impl>));
    runtime.register_sqfop(unary("ctrlEnabled", t_scalar(), "Returns whether the control with the given IDC in the topmost dialog is enabled.", unary_idc<ctrlenabled_impl>));
    runtime.register_sqfop(binary(4, "ctrlEnable", t_control(), t_boolean(), "Enables or disables the control.", binary_ctrl<ctrlenable_impl>));
    runtime.register_sqfop(unary("ctrlEnable", t_array(), "Enables or disables a control of the topmost dialog, [idc, enable].", unary_idc_array<ctrlenable_impl>));
    runtime.register_sqfop(unary("ctrlSetFocus", t_control(), "Makes the control the focused control of its display (see focusedCtrl).", ctrlsetfocus_control));
    runtime.register_sqfop(unary("focusedCtrl", t_display(), "Returns the control focused with ctrlSetFocus, or controlNull.", focusedctrl_display));

    runtime.register_sqfop(binary(4, "ctrlSetTextColor", t_control(), t_array(), "Sets the text colour [r, g, b, a].", ctrlsetcolor_control_array<&ui_control::color_text>));
    runtime.register_sqfop(binary(4, "ctrlSetBackgroundColor", t_control(), t_array(), "Sets the background colour [r, g, b, a].", ctrlsetcolor_control_array<&ui_control::color_background>));
    runtime.register_sqfop(binary(4, "ctrlSetForegroundColor", t_control(), t_array(), "Sets the foreground colour [r, g, b, a].", ctrlsetcolor_control_array<&ui_control::color_foreground>));
    runtime.register_sqfop(binary(4, "ctrlSetActiveColor", t_control(), t_array(), "Sets the active colour [r, g, b, a].", ctrlsetcolor_control_array<&ui_control::color_active>));
    runtime.register_sqfop(unary("ctrlTextColor", t_control(), "Returns the text colour (config colorText or ctrlSetTextColor).", ctrlcolor_control<&ui_control::color_text>));
    runtime.register_sqfop(unary("ctrlBackgroundColor", t_control(), "Returns the background colour (config colorBackground or ctrlSetBackgroundColor).", ctrlcolor_control<&ui_control::color_background>));
    runtime.register_sqfop(unary("ctrlForegroundColor", t_control(), "Returns the foreground colour.", ctrlcolor_control<&ui_control::color_foreground>));
    runtime.register_sqfop(binary(4, "ctrlSetTextColorSecondary", t_control(), t_array(), "Sets the secondary text colour. Validated, otherwise a no-op: nothing is rendered in this headless engine.", ctrlsetcosmeticcolor_control_array));
    runtime.register_sqfop(binary(4, "ctrlSetDisabledColor", t_control(), t_array(), "Sets the disabled colour. Validated, otherwise a no-op: nothing is rendered in this headless engine.", ctrlsetcosmeticcolor_control_array));
    runtime.register_sqfop(binary(4, "ctrlSetTooltipColorBox", t_control(), t_array(), "Sets the tooltip border colour. Validated, otherwise a no-op: nothing is rendered in this headless engine.", ctrlsetcosmeticcolor_control_array));
    runtime.register_sqfop(binary(4, "ctrlSetTooltipColorShade", t_control(), t_array(), "Sets the tooltip background colour. Validated, otherwise a no-op: nothing is rendered in this headless engine.", ctrlsetcosmeticcolor_control_array));
    runtime.register_sqfop(binary(4, "ctrlSetTooltipColorText", t_control(), t_array(), "Sets the tooltip text colour. Validated, otherwise a no-op: nothing is rendered in this headless engine.", ctrlsetcosmeticcolor_control_array));
    runtime.register_sqfop(binary(4, "ctrlSetFont", t_control(), t_string(), "Sets the font of the control.", ctrlsetfont_control_string));
    runtime.register_sqfop(binary(4, "ctrlSetFontHeight", t_control(), t_scalar(), "Sets the font height of the control.", ctrlsetfontheight_control_scalar));
    runtime.register_sqfop(unary("ctrlFontHeight", t_control(), "Returns the font height (config sizeEx/size or ctrlSetFontHeight).", ctrlfontheight_control));
    runtime.register_sqfop(unary("ctrlTextHeight", t_control(), "Returns the height of the (structured) text. No fonts are loaded in this headless engine: lines are measured with an average glyph width of half the font height and wrapped at the control width.", ctrltextheight_control));
    runtime.register_sqfop(unary("ctrlTextWidth", t_control(), "Returns the width of the longest text line. No fonts are loaded in this headless engine: an average glyph width of half the font height is used.", ctrltextwidth_control));

    runtime.register_sqfop(unary("buttonAction", t_control(), "Returns the action code of the button (config action or buttonSetAction).", unary_ctrl<buttonaction_impl>));
    runtime.register_sqfop(unary("buttonAction", t_scalar(), "Returns the action of the button with the given IDC in the topmost dialog.", unary_idc<buttonaction_impl>));
    runtime.register_sqfop(binary(4, "buttonSetAction", t_control(), t_string(), "Sets the action code run when the button is activated (see ctrlActivate).", binary_ctrl<buttonsetaction_impl>));
    runtime.register_sqfop(unary("buttonSetAction", t_array(), "Sets the action of a button of the topmost dialog, [idc, code].", unary_idc_array<buttonsetaction_impl>));
    runtime.register_sqfop(unary("ctrlActivate", t_control(), "Activates the control the way a click would: fires ButtonClick (config onButtonClick and ctrlAddEventHandler handlers) and runs its action. Disabled controls ignore it.", ctrlactivate_control));

    runtime.register_sqfop(binary(4, "getVariable", t_control(), t_string(), "Returns a variable of the control's variable space, nil if undefined.", getvariable_ui_string));
    runtime.register_sqfop(binary(4, "getVariable", t_control(), t_array(), "Returns a variable of the control's variable space, [name, default].", getvariable_ui_array));
    runtime.register_sqfop(binary(4, "setVariable", t_control(), t_array(), "Sets a variable in the control's variable space, [name, value].", setvariable_ui_array));
    runtime.register_sqfop(unary("allVariables", t_control(), "Returns the names of all variables of the control.", allvariables_ui));
    runtime.register_sqfop(binary(4, "getVariable", t_display(), t_string(), "Returns a variable of the display's variable space, nil if undefined.", getvariable_ui_string));
    runtime.register_sqfop(binary(4, "getVariable", t_display(), t_array(), "Returns a variable of the display's variable space, [name, default].", getvariable_ui_array));
    runtime.register_sqfop(binary(4, "setVariable", t_display(), t_array(), "Sets a variable in the display's variable space, [name, value].", setvariable_ui_array));
    runtime.register_sqfop(unary("allVariables", t_display(), "Returns the names of all variables of the display.", allvariables_ui));

    sqf::operators::ui::ops_ui_lists(runtime);
    sqf::operators::ui::ops_ui_misc(runtime);
}
