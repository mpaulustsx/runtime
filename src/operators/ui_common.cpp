#include "ui_common.h"
#include "ops_events.h"

#include "../opcodes/push.h"
#include "../runtime/context.h"
#include "../runtime/diagnostics/d_stacktrace.h"
#include "../runtime/d_array.h"
#include "../runtime/d_boolean.h"
#include "../runtime/d_scalar.h"
#include "../runtime/d_string.h"
#include "../runtime/frame.h"
#include "../runtime/logging.h"
#include "../runtime/parser/sqf.h"
#include "../runtime/sqfop.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <unordered_map>

namespace err = logmessage::runtime;
using namespace sqf::runtime;
using namespace sqf::types;

namespace sqf::operators::ui
{
    std::string lower(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    }

    bool iequals(std::string_view a, std::string_view b)
    {
        if (a.size() != b.size()) { return false; }
        for (size_t i = 0; i < a.size(); ++i)
        {
            if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) { return false; }
        }
        return true;
    }

    // ---- storage & handles -------------------------------------------------
    namespace
    {
        void create_builtin_displays(::sqf::runtime::runtime& runtime, ui_storage& store)
        {
            // 46: the mission display every in-game script hangs its
            // KeyDown/MouseMoving handlers on.
            auto mission = std::make_shared<ui_display>();
            mission->uid = store.next_uid++;
            mission->idd = mission_idd;
            mission->class_name = "RscDisplayMission";
            mission->builtin = true;
            store.displays.push_back(mission);

            // 12: the main map display (Arma's class name really has that
            // typo) with its map control, idc 51.
            auto map = std::make_shared<ui_display>();
            map->uid = store.next_uid++;
            map->idd = main_map_idd;
            map->class_name = "RscDiplayMainMap";
            map->builtin = true;
            map->parent = mission;
            store.displays.push_back(map);

            auto control = std::make_shared<ui_control>();
            control->uid = store.next_uid++;
            control->idc = main_map_idc;
            control->type = ct_map_main;
            control->class_name = "CA_Map";
            control->display = map;
            control->position = { safezone_x, safezone_y, safezone_w, safezone_h };
            control->position_committed = control->position;
            const auto size = world_size(runtime);
            control->map_center = { size / 2.0f, size / 2.0f };
            map->controls.push_back(control);
        }
    }

    ui_storage& storage(::sqf::runtime::runtime& runtime)
    {
        auto& store = runtime.storage<ui_storage>();
        if (!store.initialized)
        {
            store.initialized = true;
            create_builtin_displays(runtime, store);
        }
        return store;
    }

    ctrl_ptr as_ctrl(value::cref val)
    {
        if (!val.is<t_control>()) { return {}; }
        return val.data<d_control>()->value();
    }
    disp_ptr as_disp(value::cref val)
    {
        if (!val.is<t_display>()) { return {}; }
        return val.data<d_display>()->value();
    }
    value wrap(const ctrl_ptr& control) { return value(std::make_shared<d_control>(control)); }
    value wrap(const disp_ptr& display) { return value(std::make_shared<d_display>(display)); }
    value null_ctrl() { return value(std::make_shared<d_control>()); }
    value null_disp() { return value(std::make_shared<d_display>()); }

    disp_ptr display_of(const ctrl_ptr& control)
    {
        return control ? control->display.lock() : disp_ptr{};
    }

    disp_ptr find_display(::sqf::runtime::runtime& runtime, int idd)
    {
        if (idd == -1) { return {}; }
        auto& store = storage(runtime);
        for (auto it = store.displays.rbegin(); it != store.displays.rend(); ++it)
        {
            if ((*it)->idd == idd) { return *it; }
        }
        return {};
    }

    disp_ptr top_dialog(::sqf::runtime::runtime& runtime)
    {
        auto& store = storage(runtime);
        for (auto it = store.displays.rbegin(); it != store.displays.rend(); ++it)
        {
            if ((*it)->dialog) { return *it; }
        }
        return {};
    }

    disp_ptr top_display(::sqf::runtime::runtime& runtime)
    {
        auto& store = storage(runtime);
        // The main map display is only "on top" while the map is open.
        for (auto it = store.displays.rbegin(); it != store.displays.rend(); ++it)
        {
            if ((*it)->idd == main_map_idd && (*it)->builtin && !store.map_visible) { continue; }
            return *it;
        }
        return {};
    }

    ctrl_ptr find_ctrl(const std::vector<ctrl_ptr>& controls, int idc)
    {
        for (auto& control : controls)
        {
            if (control->idc == idc) { return control; }
            if (auto nested = find_ctrl(control->children, idc)) { return nested; }
        }
        return {};
    }

    void collect_ctrls(const std::vector<ctrl_ptr>& controls, std::vector<ctrl_ptr>& out)
    {
        for (auto& control : controls)
        {
            out.push_back(control);
            collect_ctrls(control->children, out);
        }
    }

    ctrl_ptr dialog_ctrl(::sqf::runtime::runtime& runtime, value::cref idc)
    {
        int id = 0;
        if (!get_int(idc, id)) { return {}; }
        auto dialog = top_dialog(runtime);
        if (!dialog) { return {}; }
        return find_ctrl(dialog->controls, id);
    }

    ctrl_ptr main_map_ctrl(::sqf::runtime::runtime& runtime)
    {
        auto display = find_display(runtime, main_map_idd);
        if (!display) { return {}; }
        return find_ctrl(display->controls, main_map_idc);
    }

    float world_size(::sqf::runtime::runtime& runtime)
    {
        // Ask worldSize itself so the map stays consistent with whatever the
        // object module reports for the (absent) terrain.
        sqf::runtime::sqfop_nular::key key{ "worldsize" };
        if (runtime.sqfop_exists(key))
        {
            auto size = runtime.sqfop_at(key).execute(runtime);
            if (size.is<t_scalar>()) { return size.data<d_scalar, float>(); }
        }
        return 15360.0f;
    }

    // ---- argument helpers --------------------------------------------------
    ::sqf::runtime::diagnostics::diag_info diag(::sqf::runtime::runtime& runtime)
    {
        return runtime.context_active().current_frame().diag_info_from_position();
    }

    bool get_number(value::cref val, float& out)
    {
        if (!val.is<t_scalar>()) { return false; }
        out = val.data<d_scalar, float>();
        return true;
    }
    bool get_int(value::cref val, int& out)
    {
        float number = 0;
        if (!get_number(val, number)) { return false; }
        out = static_cast<int>(std::floor(number + 0.5f));
        return true;
    }
    bool get_string(value::cref val, std::string& out)
    {
        if (!val.is<t_string>()) { return false; }
        out = val.data<d_string, std::string>();
        return true;
    }
    bool get_bool(value::cref val, bool& out)
    {
        if (!val.is<t_boolean>()) { return false; }
        out = val.data<d_boolean, bool>();
        return true;
    }
    std::shared_ptr<d_array> get_array(value::cref val)
    {
        if (!val.is<t_array>()) { return {}; }
        return val.data<d_array>();
    }

    void error_array_size(::sqf::runtime::runtime& runtime, size_t expected, size_t got)
    {
        runtime.__logmsg(err::ExpectedArraySizeMissmatch(diag(runtime), expected, got));
    }
    void error_array_size(::sqf::runtime::runtime& runtime, size_t expected_min, size_t expected_max, size_t got)
    {
        runtime.__logmsg(err::ExpectedArraySizeMissmatch(diag(runtime), expected_min, expected_max, got));
    }
    void error_element_type(::sqf::runtime::runtime& runtime, size_t position, ::sqf::runtime::type expected, ::sqf::runtime::type got)
    {
        runtime.__logmsg(err::ExpectedArrayTypeMissmatch(diag(runtime), position, std::vector<::sqf::runtime::type>{ expected }, got));
    }

    bool get_color(::sqf::runtime::runtime& runtime, value::cref val, ui_color& out)
    {
        auto array = get_array(val);
        if (!array)
        {
            runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_array(), val.type()));
            return false;
        }
        if (array->size() != 4)
        {
            error_array_size(runtime, 4, array->size());
            return false;
        }
        ui_color color{};
        for (size_t i = 0; i < 4; ++i)
        {
            if (!get_number(array->at(i), color[i]))
            {
                error_element_type(runtime, i, t_scalar(), array->at(i).type());
                return false;
            }
        }
        out = color;
        return true;
    }

    value color_value(const ui_color& color)
    {
        return std::vector<value>{ color[0], color[1], color[2], color[3] };
    }
    value rect_value(const ui_rect& rect)
    {
        return std::vector<value>{ rect[0], rect[1], rect[2], rect[3] };
    }

    bool get_position2d(value::cref val, float& x, float& y)
    {
        auto array = get_array(val);
        if (!array || array->size() < 2) { return false; }
        return get_number(array->at(0), x) && get_number(array->at(1), y);
    }

    value idc_rest(value::cref right)
    {
        auto array = get_array(right);
        if (array->size() == 2) { return array->at(1); }
        return std::vector<value>(array->begin() + 1, array->end());
    }

    // ---- config ------------------------------------------------------------
    sqf::runtime::config cfg_child(::sqf::runtime::runtime& runtime, const sqf::runtime::config& parent, std::string_view name)
    {
        if (parent.is_null()) { return {}; }
        auto nav = parent.navigate(runtime.confighost());
        while (!nav.empty())
        {
            for (size_t i = 0; i < nav->size(); ++i)
            {
                auto child = nav.at(i);
                if (!child.empty() && iequals(child->name, name)) { return *child; }
            }
            nav = nav.parent_inherited();
        }
        return {};
    }

    sqf::runtime::config cfg_root_child(::sqf::runtime::runtime& runtime, std::string_view name)
    {
        return cfg_child(runtime, *runtime.confighost().root(), name);
    }

    bool cfg_is_class(::sqf::runtime::runtime& runtime, const sqf::runtime::config& cfg)
    {
        if (cfg.is_null()) { return false; }
        auto nav = cfg.navigate(runtime.confighost());
        return !nav.empty() && nav.is_config_class();
    }

    std::vector<sqf::runtime::config> cfg_subclasses(::sqf::runtime::runtime& runtime, const sqf::runtime::config& cls)
    {
        std::vector<sqf::runtime::config> chain;
        if (cls.is_null()) { return {}; }
        for (auto nav = cls.navigate(runtime.confighost()); !nav.empty(); nav = nav.parent_inherited())
        {
            chain.push_back(*nav);
        }
        // Most-base class first, so base entries keep their position and a
        // derived class overriding one replaces it in place.
        std::vector<std::pair<std::string, sqf::runtime::config>> ordered;
        for (auto it = chain.rbegin(); it != chain.rend(); ++it)
        {
            auto nav = it->navigate(runtime.confighost());
            for (size_t i = 0; i < nav->size(); ++i)
            {
                auto child = nav.at(i);
                if (child.empty() || !child.is_config_class()) { continue; }
                auto name = lower(child->name);
                auto found = std::find_if(ordered.begin(), ordered.end(), [&](const auto& entry) { return entry.first == name; });
                if (found != ordered.end()) { found->second = *child; }
                else { ordered.emplace_back(name, *child); }
            }
        }
        std::vector<sqf::runtime::config> result;
        for (auto& entry : ordered) { result.push_back(entry.second); }
        return result;
    }

    std::optional<value> cfg_value(::sqf::runtime::runtime& runtime, const sqf::runtime::config& cls, std::string_view name)
    {
        auto entry = cfg_child(runtime, cls, name);
        if (entry.is_null()) { return {}; }
        auto nav = entry.navigate(runtime.confighost());
        if (nav.empty() || nav->value.empty()) { return {}; }
        return nav->value;
    }

    namespace
    {
        bool number_of(value::cref val, float& out)
        {
            if (val.is<t_scalar>()) { out = val.data<d_scalar, float>(); return true; }
            if (val.is<t_string>()) { return eval_expression(val.data<d_string, std::string>(), out); }
            return false;
        }
    }

    bool cfg_number(::sqf::runtime::runtime& runtime, const sqf::runtime::config& cls, std::string_view name, float& out)
    {
        auto val = cfg_value(runtime, cls, name);
        return val.has_value() && number_of(*val, out);
    }

    bool cfg_string(::sqf::runtime::runtime& runtime, const sqf::runtime::config& cls, std::string_view name, std::string& out)
    {
        auto val = cfg_value(runtime, cls, name);
        if (!val.has_value()) { return false; }
        if (val->is<t_string>()) { out = val->data<d_string, std::string>(); return true; }
        if (val->is<t_scalar>()) { out = val->data()->to_string(); return true; }
        return false;
    }

    bool cfg_color(::sqf::runtime::runtime& runtime, const sqf::runtime::config& cls, std::string_view name, ui_color& out)
    {
        auto val = cfg_value(runtime, cls, name);
        if (!val.has_value() || !val->is<t_array>()) { return false; }
        auto array = val->data<d_array>();
        if (array->size() < 4) { return false; }
        ui_color color{};
        for (size_t i = 0; i < 4; ++i)
        {
            if (!number_of(array->at(i), color[i])) { color[i] = 0.0f; }
        }
        out = color;
        return true;
    }

    // ---- config expression evaluator ---------------------------------------
    namespace
    {
        class expression_parser
        {
            const std::string& m_text;
            size_t m_pos = 0;
            bool m_ok = true;

            void skip_ws() { while (m_pos < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_pos]))) { ++m_pos; } }
            bool peek_char(char c) { skip_ws(); return m_pos < m_text.size() && m_text[m_pos] == c; }
            bool take_char(char c) { if (peek_char(c)) { ++m_pos; return true; } return false; }
            std::string peek_word()
            {
                skip_ws();
                size_t end = m_pos;
                while (end < m_text.size() && (std::isalnum(static_cast<unsigned char>(m_text[end])) || m_text[end] == '_')) { ++end; }
                if (end == m_pos || std::isdigit(static_cast<unsigned char>(m_text[m_pos]))) { return {}; }
                return lower(m_text.substr(m_pos, end - m_pos));
            }
            bool take_word(const std::string& word)
            {
                if (peek_word() != word) { return false; }
                m_pos += word.size();
                return true;
            }
            bool take_string()
            {
                skip_ws();
                if (m_pos >= m_text.size() || (m_text[m_pos] != '"' && m_text[m_pos] != '\'')) { return false; }
                const char quote = m_text[m_pos++];
                while (m_pos < m_text.size())
                {
                    if (m_text[m_pos] == quote)
                    {
                        if (m_pos + 1 < m_text.size() && m_text[m_pos + 1] == quote) { m_pos += 2; continue; }
                        ++m_pos;
                        return true;
                    }
                    ++m_pos;
                }
                return false;
            }

            double fail() { m_ok = false; return 0.0; }

            double primary()
            {
                skip_ws();
                if (m_pos >= m_text.size()) { return fail(); }
                if (take_char('(')) { auto v = parse(0); if (!take_char(')')) { return fail(); } return v; }
                if (take_char('-')) { return -primary(); }
                if (take_char('+')) { return primary(); }
                const char c = m_text[m_pos];
                if (std::isdigit(static_cast<unsigned char>(c)) || c == '.')
                {
                    if (c == '0' && m_pos + 1 < m_text.size() && (m_text[m_pos + 1] == 'x' || m_text[m_pos + 1] == 'X'))
                    {
                        // Accumulated as a double: "0x" without digits is
                        // malformed, and a constant too long for an integer
                        // must not throw (std::stoll did, killing the VM).
                        size_t end = m_pos + 2;
                        double v = 0;
                        while (end < m_text.size() && std::isxdigit(static_cast<unsigned char>(m_text[end])))
                        {
                            const char digit = static_cast<char>(std::tolower(static_cast<unsigned char>(m_text[end])));
                            v = v * 16 + (digit <= '9' ? digit - '0' : digit - 'a' + 10);
                            ++end;
                        }
                        if (end == m_pos + 2) { return fail(); }
                        m_pos = end;
                        return v;
                    }
                    size_t used = 0;
                    double v = 0;
                    try { v = std::stod(m_text.substr(m_pos), &used); }
                    catch (...) { return fail(); }
                    m_pos += used;
                    return v;
                }
                auto word = peek_word();
                if (word.empty()) { return fail(); }
                m_pos += word.size();
                if (word == "safezonex" || word == "safezonexabs") { return safezone_x; }
                if (word == "safezoney") { return safezone_y; }
                if (word == "safezonew" || word == "safezonewabs") { return safezone_w; }
                if (word == "safezoneh") { return safezone_h; }
                if (word == "pixelw") { return safezone_w / screen_width_px; }
                if (word == "pixelh") { return safezone_h / screen_height_px; }
                if (word == "pi") { return 3.14159265358979; }
                if (word == "getresolution")
                {
                    if (!take_word("select")) { return fail(); }
                    auto index = static_cast<int>(primary());
                    const double resolution[] = { screen_width_px, screen_height_px, screen_width_px, screen_height_px, screen_width_px / screen_height_px, interface_scale };
                    return index >= 0 && index < 6 ? resolution[index] : fail();
                }
                if (word == "profilenamespace" || word == "uinamespace" || word == "missionnamespace")
                {
                    // [name, default] - nothing is stored for the UI in this
                    // headless engine, so the default is what Arma would use.
                    if (!take_word("getvariable") || !take_char('[') || !take_string() || !take_char(',')) { return fail(); }
                    auto v = parse(0);
                    if (!take_char(']')) { return fail(); }
                    return v;
                }
                return fail();
            }

            static int precedence(const std::string& op)
            {
                if (op == "+" || op == "-" || op == "min" || op == "max") { return 6; }
                if (op == "*" || op == "/" || op == "%" || op == "mod") { return 7; }
                if (op == "^") { return 8; }
                return -1;
            }

            std::string peek_operator()
            {
                skip_ws();
                if (m_pos >= m_text.size()) { return {}; }
                const char c = m_text[m_pos];
                if (c == '+' || c == '-' || c == '*' || c == '/' || c == '%' || c == '^') { return std::string(1, c); }
                auto word = peek_word();
                if (word == "min" || word == "max" || word == "mod") { return word; }
                return {};
            }

        public:
            explicit expression_parser(const std::string& text) : m_text(text) {}

            double parse(int min_precedence)
            {
                auto left = primary();
                while (m_ok)
                {
                    auto op = peek_operator();
                    auto prec = precedence(op);
                    if (op.empty() || prec < min_precedence || prec < 0) { break; }
                    m_pos += op.size();
                    auto right = parse(prec + 1);
                    if (op == "+") { left += right; }
                    else if (op == "-") { left -= right; }
                    else if (op == "*") { left *= right; }
                    else if (op == "/") { left = right == 0 ? 0 : left / right; }
                    else if (op == "%" || op == "mod") { left = right == 0 ? 0 : std::fmod(left, right); }
                    else if (op == "^") { left = std::pow(left, right); }
                    else if (op == "min") { left = std::min(left, right); }
                    else if (op == "max") { left = std::max(left, right); }
                }
                return left;
            }

            bool finished() { skip_ws(); return m_ok && m_pos == m_text.size(); }
        };
    }

    bool eval_expression(const std::string& expression, float& out)
    {
        expression_parser parser(expression);
        auto result = parser.parse(0);
        if (!parser.finished()) { return false; }
        out = static_cast<float>(result);
        return true;
    }

    // ---- creation / destruction -------------------------------------------
    int guess_control_type(::sqf::runtime::runtime& runtime, const sqf::runtime::config& cls, const std::string& class_name, bool& known)
    {
        // Arma's own base classes (ui_f) are not part of a mission config;
        // map the common ones so ctrlCreate ["RscListBox", ...] still yields
        // a control of the right type.
        static const std::unordered_map<std::string, int> engine_classes{
            { "rsctext", 0 }, { "rscpicture", 0 }, { "rscpicturekeepaspect", 0 }, { "rscframe", 0 }, { "rscbackground", 0 },
            { "rsctitle", 0 }, { "rscline", 0 }, { "igui_back", 0 }, { "iguiback", 0 },
            { "rscbutton", 1 }, { "rscbuttonarsenal", 1 }, { "rscedit", 2 }, { "rscslider", 3 }, { "rscxslider", 43 },
            { "rsccombo", 4 }, { "rsclistbox", 5 }, { "rsctoolbox", 6 }, { "rsccheckboxes", 7 }, { "rscprogress", 8 },
            { "rschtml", 9 }, { "rscactivetext", 11 }, { "rsctree", 12 }, { "rscstructuredtext", 13 },
            { "rsccontrolsgroup", 15 }, { "rsccontrolsgroupnoscrollbars", 15 }, { "rsccontrolsgroupnohscrollbars", 15 },
            { "rsccontrolsgroupnovscrollbars", 15 }, { "rscshortcutbutton", 16 }, { "rscbuttonmenu", 16 },
            { "rscbuttonmenuok", 16 }, { "rscbuttonmenucancel", 16 }, { "rscxlistbox", 42 }, { "rscxcombo", 44 },
            { "rsccheckbox", 77 }, { "rscmapcontrol", 101 }, { "rsclistnbox", 102 },
        };
        known = false;
        if (!cls.is_null())
        {
            float type = 0;
            if (cfg_number(runtime, cls, "type", type)) { known = true; return static_cast<int>(type); }
            for (auto nav = cls.navigate(runtime.confighost()); !nav.empty(); nav = nav.parent_inherited())
            {
                auto found = engine_classes.find(lower(nav->name));
                if (found != engine_classes.end()) { known = true; return found->second; }
            }
        }
        auto found = engine_classes.find(lower(class_name));
        if (found != engine_classes.end()) { known = true; return found->second; }
        return ct_static;
    }

    namespace
    {
        void apply_control_config(::sqf::runtime::runtime& runtime, ui_control& control, const sqf::runtime::config& cls)
        {
            float number = 0;
            std::string text;
            if (cfg_number(runtime, cls, "style", number)) { control.style = static_cast<int>(number); }
            if (cfg_string(runtime, cls, "text", text)) { control.text = text; }
            if (cfg_string(runtime, cls, "tooltip", text)) { control.tooltip = text; }
            if (cfg_string(runtime, cls, "font", text)) { control.font = text; }
            if (cfg_string(runtime, cls, "action", text)) { control.action = text; control.has_action = true; }
            if (cfg_number(runtime, cls, "sizeEx", number) || cfg_number(runtime, cls, "size", number)) { control.font_height = number; }
            ui_rect rect{ 0.0f, 0.0f, 0.0f, 0.0f };
            const char* keys[] = { "x", "y", "w", "h" };
            for (size_t i = 0; i < 4; ++i) { if (cfg_number(runtime, cls, keys[i], number)) { rect[i] = number; } }
            control.position = rect;
            control.position_committed = rect;
            if (cfg_number(runtime, cls, "fade", number)) { control.fade = control.fade_committed = number; }
            cfg_color(runtime, cls, "colorText", control.color_text);
            cfg_color(runtime, cls, "colorBackground", control.color_background);
            cfg_color(runtime, cls, "colorActive", control.color_active);
            if (!cfg_color(runtime, cls, "colorForeground", control.color_foreground)) { control.color_foreground = control.color_text; }
            if (auto columns = cfg_value(runtime, cls, "columns"); columns.has_value() && columns->is<t_array>())
            {
                for (auto& column : *columns->data<d_array>())
                {
                    float position = 0;
                    if (number_of(column, position)) { control.columns.push_back(position); }
                }
            }
            if (cfg_number(runtime, cls, "scaleDefault", number)) { control.map_scale = number; }
        }

        void add_to_parent(const disp_ptr& display, const ctrl_ptr& group, const ctrl_ptr& control)
        {
            if (group) { group->children.push_back(control); }
            else if (display) { display->controls.push_back(control); }
        }

        void instantiate_section(::sqf::runtime::runtime& runtime, const disp_ptr& display, const ctrl_ptr& group,
            const sqf::runtime::config& owner, std::string_view section, std::vector<ctrl_ptr>& created)
        {
            auto entry = cfg_child(runtime, owner, section);
            if (entry.is_null()) { return; }
            if (cfg_is_class(runtime, entry))
            {
                for (auto& sub : cfg_subclasses(runtime, entry))
                {
                    create_control(runtime, display, group, sub, std::string(sub.name()), {}, created);
                }
                return;
            }
            // Old style: controls[] = {"ClassA", "ClassB"}; naming
            // subclasses of the owner (or root classes).
            auto list = cfg_value(runtime, owner, section);
            if (!list.has_value() || !list->is<t_array>()) { return; }
            for (auto& name_value : *list->data<d_array>())
            {
                std::string name;
                if (!get_string(name_value, name)) { continue; }
                auto cls = cfg_child(runtime, owner, name);
                if (cls.is_null()) { cls = cfg_root_child(runtime, name); }
                if (cls.is_null()) { continue; }
                create_control(runtime, display, group, cls, std::string(cls.name()), {}, created);
            }
        }
    }

    ctrl_ptr create_control(::sqf::runtime::runtime& runtime, const disp_ptr& display, const ctrl_ptr& group,
        const sqf::runtime::config& cls, const std::string& class_name, std::optional<int> idc, std::vector<ctrl_ptr>& created)
    {
        auto& store = storage(runtime);
        auto control = std::make_shared<ui_control>();
        control->uid = store.next_uid++;
        control->class_name = class_name;
        control->config = cls;
        control->display = display;
        control->group = group;
        bool known = false;
        control->type = guess_control_type(runtime, cls, class_name, known);
        if (!cls.is_null())
        {
            float number = -1;
            if (cfg_number(runtime, cls, "idc", number)) { control->idc = static_cast<int>(number); }
            apply_control_config(runtime, *control, cls);
        }
        if (idc.has_value()) { control->idc = *idc; }
        if (control->type == ct_map || control->type == ct_map_main)
        {
            const auto size = world_size(runtime);
            control->map_center = { size / 2.0f, size / 2.0f };
        }
        if ((control->type == ct_listnbox) && control->columns.empty()) { control->columns.push_back(0.0f); }
        add_to_parent(display, group, control);
        created.push_back(control);
        if (!cls.is_null())
        {
            instantiate_section(runtime, display, control, cls, "controls", created);
        }
        return control;
    }

    disp_ptr create_display(::sqf::runtime::runtime& runtime, const sqf::runtime::config& cls, const std::string& class_name,
        const disp_ptr& parent, bool dialog, bool title, std::vector<ctrl_ptr>& created)
    {
        auto& store = storage(runtime);
        auto display = std::make_shared<ui_display>();
        display->uid = store.next_uid++;
        display->class_name = class_name;
        display->config = cls;
        display->parent = parent;
        display->dialog = dialog;
        display->title = title;
        float idd = -1;
        if (cfg_number(runtime, cls, "idd", idd)) { display->idd = static_cast<int>(idd); }
        instantiate_section(runtime, display, nullptr, cls, "controlsBackground", created);
        instantiate_section(runtime, display, nullptr, cls, "objects", created);
        instantiate_section(runtime, display, nullptr, cls, "controls", created);
        if (!title) { store.displays.push_back(display); }
        return display;
    }

    bool delete_control(const ctrl_ptr& control)
    {
        if (!control) { return false; }
        auto erase_from = [&](std::vector<ctrl_ptr>& list)
        {
            auto found = std::find(list.begin(), list.end(), control);
            if (found == list.end()) { return false; }
            list.erase(found);
            return true;
        };
        if (auto group = control->group.lock()) { return erase_from(group->children); }
        if (auto display = control->display.lock()) { return erase_from(display->controls); }
        return false;
    }

    void queue_load_events(event_batch& batch, const std::vector<ctrl_ptr>& created, const disp_ptr& display)
    {
        for (auto& control : created) { batch.control_event(control, "Load", std::vector<value>{ wrap(control) }); }
        if (display) { batch.display_event(display, "Load", std::vector<value>{ wrap(display) }); }
    }

    void close_display(::sqf::runtime::runtime& runtime, const disp_ptr& display, int exit_code, event_batch& batch)
    {
        // A display is closed once: its Unload handlers (which may close it
        // again, or close its parent from a child) are queued already.
        if (!display || display->closing) { return; }
        display->closing = true;
        auto& store = storage(runtime);
        // Child displays go first (topmost first), like Arma closes them
        // together with their parent.
        std::vector<disp_ptr> children;
        for (auto it = store.displays.rbegin(); it != store.displays.rend(); ++it)
        {
            if ((*it)->parent.lock() == display) { children.push_back(*it); }
        }
        for (auto& child : children) { close_display(runtime, child, exit_code, batch); }

        auto found = std::find(store.displays.begin(), store.displays.end(), display);
        if (found != store.displays.end()) { store.displays.erase(found); }
        // A cutRsc/titleRsc resource is owned by its layer, which it leaves.
        if (display->title)
        {
            auto layer = std::find_if(store.layers.begin(), store.layers.end(), [&](const auto& entry) { return entry.second == display; });
            if (layer != store.layers.end())
            {
                store.layer_texts.erase(layer->first);
                store.layers.erase(layer);
            }
        }
        batch.keep_alive(display);
        batch.display_event(display, "Unload", std::vector<value>{ wrap(display), static_cast<float>(exit_code) });
        std::vector<ctrl_ptr> controls;
        collect_ctrls(display->controls, controls);
        for (auto& control : controls)
        {
            batch.control_event(control, "Unload", std::vector<value>{ wrap(control), static_cast<float>(exit_code) });
        }
    }

    // ---- events ------------------------------------------------------------
    namespace
    {
        // Drops whatever an event handler left on the value stack.
        class discard_result_behavior : public frame::behavior
        {
        public:
            result enact(::sqf::runtime::runtime& runtime, frame& frame) override
            {
                runtime.context_active().clear_values();
                return result::ok;
            }
        };

        // Error boundary of one handler. Arma runs every UI event handler on
        // its own: a script error in one is reported and ends that handler,
        // while the other handlers and the script that fired the event carry
        // on. The runtime pushed the stacktrace of the failure; it is logged
        // like the one of a script that dies, then the handler ends.
        class handler_error_behavior : public frame::behavior
        {
        public:
            result enact(::sqf::runtime::runtime& runtime, frame& frame) override
            {
                // An uncaught throw: throw reports it as an error, which then
                // ends the handler through this behavior.
                if (!runtime.__runtime_error()) { return result::fail; }
                auto val = runtime.context_active().pop_value();
                if (val.has_value() && val->is<::sqf::runtime::t_stacktrace>())
                {
                    auto stacktrace = val->data<::sqf::types::d_stacktrace>()->value();
                    // Holds the error messages, which are logged already.
                    stacktrace.value = {};
                    auto location = stacktrace.frames.empty() ? frame.diag_info_from_position() : stacktrace.frames.front().diag_info_from_position();
                    runtime.__logmsg(err::Stacktrace(location, stacktrace));
                }
                runtime.context_active().clear_values();
                return result::seek_end;
            }
        };

        // Bottom frame of a batch: keeps the command result (pushed by its
        // only instruction) and releases what had to outlive the handlers.
        class keep_result_behavior : public frame::behavior
        {
            std::vector<std::shared_ptr<void>> m_keep_alive;
        public:
            explicit keep_result_behavior(std::vector<std::shared_ptr<void>> keep_alive) : m_keep_alive(std::move(keep_alive)) {}
            result enact(::sqf::runtime::runtime& runtime, frame& frame) override
            {
                auto top = runtime.context_active().pop_value();
                runtime.context_active().clear_values();
                if (top.has_value()) { runtime.context_active().push_value(*top); }
                m_keep_alive.clear();
                return result::ok;
            }
        };
    }

    void event_batch::code(const instruction_set& code, value arguments, const std::string& event_name, std::optional<value> this_args, size_t handler_id)
    {
        if (code.empty()) { return; }
        pending entry{ code, {} };
        entry.variables.emplace_back("_this", std::move(arguments));
        entry.variables.emplace_back("_thisEvent", event_name);
        entry.variables.emplace_back("_thisEventHandler", static_cast<float>(handler_id));
        if (this_args.has_value()) { entry.variables.emplace_back("_thisArgs", *this_args); }
        m_frames.push_back(std::move(entry));
    }

    void event_batch::code_string(const std::string& source, value arguments, const std::string& event_name)
    {
        if (std::all_of(source.begin(), source.end(), [](unsigned char c) { return std::isspace(c); })) { return; }
        auto path = diag(m_runtime).path;
        auto parsed = m_runtime.parser_sqf().parse(m_runtime, source, path);
        if (!parsed.has_value())
        {
            m_runtime.__logmsg(err::WarningMessage(diag(m_runtime), "UI", "Could not compile the " + event_name + " handler: " + source));
            return;
        }
        code(*parsed, std::move(arguments), event_name);
    }

    void event_batch::config_handler(const sqf::runtime::config& cls, const std::string& event, value arguments)
    {
        if (cls.is_null()) { return; }
        std::string source;
        if (cfg_string(m_runtime, cls, "on" + event, source)) { code_string(source, std::move(arguments), event); }
    }

    void event_batch::scripted(const std::string& family, value::cref target, const std::string& event, value arguments)
    {
        for (auto& handler : scripted_target_event_handlers(m_runtime, family, target, event))
        {
            std::optional<value> this_args;
            if (!handler.arguments.empty() && !handler.arguments_are_this) { this_args = handler.arguments; }
            code(handler.code, handler.arguments_are_this ? handler.arguments : arguments, handler.event, this_args, handler.id);
        }
    }

    void event_batch::scripted_global(const std::string& family, const std::string& event, value arguments)
    {
        for (auto& handler : scripted_global_event_handlers(m_runtime, family, event))
        {
            std::optional<value> this_args;
            if (!handler.arguments.empty() && !handler.arguments_are_this) { this_args = handler.arguments; }
            code(handler.code, handler.arguments_are_this ? handler.arguments : arguments, handler.event, this_args, handler.id);
        }
    }

    void event_batch::control_event(const ctrl_ptr& control, const std::string& event, value arguments)
    {
        if (!control) { return; }
        config_handler(control->config, event, arguments);
        scripted("control", wrap(control), event, arguments);
    }

    void event_batch::display_event(const disp_ptr& display, const std::string& event, value arguments)
    {
        if (!display) { return; }
        config_handler(display->config, event, arguments);
        scripted("display", wrap(display), event, arguments);
    }

    value event_batch::commit(value result)
    {
        if (m_frames.empty())
        {
            m_keep_alive.clear();
            return result;
        }
        auto& context = m_runtime.context_active();
        auto push = std::make_shared<sqf::opcodes::push>(result);
        push->diag_info(diag(m_runtime));
        frame carrier(m_runtime.default_value_scope(), instruction_set{ push }, std::make_shared<keep_result_behavior>(std::move(m_keep_alive)));
        carrier.bubble_variable(false);
        context.push_frame(carrier);
        for (auto it = m_frames.rbegin(); it != m_frames.rend(); ++it)
        {
            frame handler(m_runtime.default_value_scope(), it->code, std::make_shared<discard_result_behavior>(), std::make_shared<handler_error_behavior>());
            handler.bubble_variable(false);
            for (auto& variable : it->variables) { handler[variable.first] = variable.second; }
            context.push_frame(handler);
        }
        m_frames.clear();
        m_keep_alive.clear();
        // The value returned here is pushed into the topmost handler frame
        // and discarded with it; the carrier frame delivers the real result.
        return {};
    }
}
