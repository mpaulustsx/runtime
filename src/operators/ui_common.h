#pragma once
// Internal helpers shared by ops_ui.cpp, ops_ui_lists.cpp and ops_ui_misc.cpp.
#include "d_ui.h"
#include "../runtime/d_array.h"
#include "../runtime/d_scalar.h"
#include "../runtime/d_string.h"
#include "../runtime/d_boolean.h"
#include "../runtime/d_code.h"
#include "../runtime/confighost.h"
#include "../runtime/instruction_set.h"
#include "../runtime/runtime.h"
#include "../runtime/value.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sqf::operators::ui
{
    using ctrl_ptr = std::shared_ptr<::sqf::types::ui_control>;
    using disp_ptr = std::shared_ptr<::sqf::types::ui_display>;
    using ::sqf::runtime::value;

    // Fixed virtual screen: 1920x1080 (16:9) with Arma's default "Normal"
    // interface size (uiScale 0.7). The 4:3 safe area [0,0,1,1] is centred,
    // so safeZoneX + safeZoneW / 2 == 0.5 and safeZoneY + safeZoneH / 2 == 0.5.
    constexpr float screen_width_px = 1920.0f;
    constexpr float screen_height_px = 1080.0f;
    constexpr float interface_scale = 0.7f;
    constexpr float safezone_h = 1.0f / interface_scale;
    constexpr float safezone_w = safezone_h * (4.0f / 3.0f);
    constexpr float safezone_x = 0.5f - safezone_w / 2.0f;
    constexpr float safezone_y = 0.5f - safezone_h / 2.0f;

    // Main map display (12) and its map control (51), always present.
    constexpr int main_map_idd = 12;
    constexpr int main_map_idc = 51;
    constexpr int mission_idd = 46;

    // Control types (CT_*) that matter for defaults.
    constexpr int ct_static = 0;
    constexpr int ct_button = 1;
    constexpr int ct_edit = 2;
    constexpr int ct_slider = 3;
    constexpr int ct_combo = 4;
    constexpr int ct_listbox = 5;
    constexpr int ct_progress = 8;
    constexpr int ct_tree = 12;
    constexpr int ct_structured_text = 13;
    constexpr int ct_controls_group = 15;
    constexpr int ct_shortcutbutton = 16;
    constexpr int ct_checkbox = 77;
    constexpr int ct_map = 100;
    constexpr int ct_map_main = 101;
    constexpr int ct_listnbox = 102;

    std::string lower(std::string text);
    bool iequals(std::string_view a, std::string_view b);

    // ---- storage & handles -------------------------------------------------
    ::sqf::types::ui_storage& storage(::sqf::runtime::runtime& runtime);
    ctrl_ptr as_ctrl(value::cref val);
    disp_ptr as_disp(value::cref val);
    value wrap(const ctrl_ptr& control);
    value wrap(const disp_ptr& display);
    value null_ctrl();
    value null_disp();

    disp_ptr display_of(const ctrl_ptr& control);
    disp_ptr find_display(::sqf::runtime::runtime& runtime, int idd);
    disp_ptr top_dialog(::sqf::runtime::runtime& runtime);
    disp_ptr top_display(::sqf::runtime::runtime& runtime);
    // Control of the topmost dialog with the given IDC (the "IDC" syntax of
    // lbAdd, ctrlSetText, ... acts on the topmost user dialog).
    ctrl_ptr dialog_ctrl(::sqf::runtime::runtime& runtime, value::cref idc);
    ctrl_ptr find_ctrl(const std::vector<ctrl_ptr>& controls, int idc);
    void collect_ctrls(const std::vector<ctrl_ptr>& controls, std::vector<ctrl_ptr>& out);
    ctrl_ptr main_map_ctrl(::sqf::runtime::runtime& runtime);
    float world_size(::sqf::runtime::runtime& runtime);

    // ---- argument helpers --------------------------------------------------
    ::sqf::runtime::diagnostics::diag_info diag(::sqf::runtime::runtime& runtime);
    bool get_number(value::cref val, float& out);
    bool get_int(value::cref val, int& out);
    bool get_string(value::cref val, std::string& out);
    bool get_bool(value::cref val, bool& out);
    std::shared_ptr<::sqf::types::d_array> get_array(value::cref val);
    // Reads an [r,g,b,a] colour, logging a type error on bad input.
    bool get_color(::sqf::runtime::runtime& runtime, value::cref val, ::sqf::types::ui_color& out);
    value color_value(const ::sqf::types::ui_color& color);
    value rect_value(const ::sqf::types::ui_rect& rect);
    // Logs "expected array of N" / element type errors.
    void error_array_size(::sqf::runtime::runtime& runtime, size_t expected, size_t got);
    void error_array_size(::sqf::runtime::runtime& runtime, size_t expected_min, size_t expected_max, size_t got);
    void error_element_type(::sqf::runtime::runtime& runtime, size_t position, ::sqf::runtime::type expected, ::sqf::runtime::type got);
    // [x, y] / [x, y, z] position array -> x, y.
    bool get_position2d(value::cref val, float& x, float& y);

    // ---- config ------------------------------------------------------------
    // Arma config lookups are case-insensitive; the VM's own ones are not.
    ::sqf::runtime::config cfg_child(::sqf::runtime::runtime& runtime, const ::sqf::runtime::config& parent, std::string_view name);
    ::sqf::runtime::config cfg_root_child(::sqf::runtime::runtime& runtime, std::string_view name);
    // Subclasses in declaration order, inherited ones included.
    std::vector<::sqf::runtime::config> cfg_subclasses(::sqf::runtime::runtime& runtime, const ::sqf::runtime::config& cls);
    bool cfg_is_class(::sqf::runtime::runtime& runtime, const ::sqf::runtime::config& cfg);
    std::optional<value> cfg_value(::sqf::runtime::runtime& runtime, const ::sqf::runtime::config& cls, std::string_view name);
    bool cfg_number(::sqf::runtime::runtime& runtime, const ::sqf::runtime::config& cls, std::string_view name, float& out);
    bool cfg_string(::sqf::runtime::runtime& runtime, const ::sqf::runtime::config& cls, std::string_view name, std::string& out);
    bool cfg_color(::sqf::runtime::runtime& runtime, const ::sqf::runtime::config& cls, std::string_view name, ::sqf::types::ui_color& out);
    // Evaluates a config number expression such as
    // "safeZoneX + 0.1 * safeZoneW" (Arma evaluates them as SQF; the
    // subset understood here is numbers, + - * / % ^ min max, parentheses,
    // safeZone*/pixel* and profileNamespace getVariable [name, default]).
    bool eval_expression(const std::string& expression, float& out);

    // ---- creation / destruction -------------------------------------------
    int guess_control_type(::sqf::runtime::runtime& runtime, const ::sqf::runtime::config& cls, const std::string& class_name, bool& known);
    ctrl_ptr create_control(::sqf::runtime::runtime& runtime, const disp_ptr& display, const ctrl_ptr& group,
        const ::sqf::runtime::config& cls, const std::string& class_name, std::optional<int> idc, std::vector<ctrl_ptr>& created);
    disp_ptr create_display(::sqf::runtime::runtime& runtime, const ::sqf::runtime::config& cls, const std::string& class_name,
        const disp_ptr& parent, bool dialog, bool title, std::vector<ctrl_ptr>& created);
    bool delete_control(const ctrl_ptr& control);

    class event_batch;
    // Closes a display and its child displays; Unload handlers are queued on
    // the batch, which also keeps the displays alive until they ran.
    void close_display(::sqf::runtime::runtime& runtime, const disp_ptr& display, int exit_code, event_batch& batch);
    void queue_load_events(event_batch& batch, const std::vector<ctrl_ptr>& created, const disp_ptr& display);

    // ---- events ------------------------------------------------------------
    // Collects event handler invocations (config "on<Event>" attributes and
    // handlers added with ctrlAddEventHandler/displayAddEventHandler/...)
    // and runs them right after the current command, before the calling
    // script continues - the way Arma runs onLoad during createDialog. The
    // handlers' own return values are discarded, so commit() hands the
    // command's real result back to the caller.
    class event_batch
    {
    public:
        explicit event_batch(::sqf::runtime::runtime& runtime) : m_runtime(runtime) {}
        void code(const ::sqf::runtime::instruction_set& code, value arguments, const std::string& event_name, std::optional<value> this_args = {}, size_t handler_id = 0);
        void code_string(const std::string& code, value arguments, const std::string& event_name);
        void config_handler(const ::sqf::runtime::config& cls, const std::string& event, value arguments);
        void scripted(const std::string& family, value::cref target, const std::string& event, value arguments);
        void scripted_global(const std::string& family, const std::string& event, value arguments);
        void control_event(const ctrl_ptr& control, const std::string& event, value arguments);
        void display_event(const disp_ptr& display, const std::string& event, value arguments);
        void keep_alive(std::shared_ptr<void> object) { m_keep_alive.push_back(std::move(object)); }
        bool empty() const { return m_frames.empty(); }
        // Must be returned by the command callback.
        value commit(value result);
    private:
        struct pending
        {
            ::sqf::runtime::instruction_set code;
            std::vector<std::pair<std::string, value>> variables;
        };
        ::sqf::runtime::runtime& m_runtime;
        std::vector<pending> m_frames;
        std::vector<std::shared_ptr<void>> m_keep_alive;
    };

    // ---- registration helpers ---------------------------------------------
    using ctrl_unary_fn = value(*)(::sqf::runtime::runtime&, const ctrl_ptr&);
    using ctrl_binary_fn = value(*)(::sqf::runtime::runtime&, const ctrl_ptr&, value::cref);

    template<ctrl_unary_fn F>
    value unary_ctrl(::sqf::runtime::runtime& runtime, value::cref right) { return F(runtime, as_ctrl(right)); }
    template<ctrl_unary_fn F>
    value unary_idc(::sqf::runtime::runtime& runtime, value::cref right) { return F(runtime, dialog_ctrl(runtime, right)); }
    template<ctrl_binary_fn F>
    value binary_ctrl(::sqf::runtime::runtime& runtime, value::cref left, value::cref right) { return F(runtime, as_ctrl(left), right); }
    // [idc, a] -> F(ctrl, a); [idc, a, b, ...] -> F(ctrl, [a, b, ...])
    value idc_rest(value::cref right);
    template<ctrl_binary_fn F>
    value unary_idc_array(::sqf::runtime::runtime& runtime, value::cref right)
    {
        auto array = get_array(right);
        if (!array || array->size() < 2)
        {
            error_array_size(runtime, 2, array ? array->size() : 0);
            return F(runtime, ctrl_ptr{}, value{});
        }
        return F(runtime, dialog_ctrl(runtime, array->at(0)), idc_rest(right));
    }

    void ops_ui_lists(::sqf::runtime::runtime& runtime);
    void ops_ui_misc(::sqf::runtime::runtime& runtime);
}
