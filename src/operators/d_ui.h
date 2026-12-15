#pragma once
#include "../runtime/data.h"
#include "../runtime/type.h"
#include "../runtime/value.h"
#include "../runtime/value_scope.h"
#include "../runtime/runtime.h"
#include "../runtime/confighost.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace sqf
{
    namespace types
    {
        // Headless backing for the DISPLAY and CONTROL data types.
        //
        // Nothing is ever rendered by this engine: a display is just an
        // ordered list of controls plus an idd, and a control is the state a
        // script can set and read back (text, position, fade, colours, list
        // rows, tree nodes, ...). Displays are owned by ui_storage (or by a
        // title layer for cutRsc/titleRsc resources), controls by their
        // display or controls group. The d_display/d_control values held by
        // scripts only keep weak references, so closing a display or deleting
        // a control turns every handle to it into a null one - exactly what
        // isNull reports in Arma afterwards. Both inherit value_scope so
        // setVariable/getVariable work on them like they do in Arma.
        using ui_color = std::array<float, 4>;
        using ui_rect = std::array<float, 4>;

        // One listbox row or one listnbox cell (or one tree node's payload).
        struct ui_item
        {
            std::string text;
            std::string text_right;
            std::string data;
            std::string tooltip;
            std::string picture;
            std::string picture_right;
            float value = 0.0f;
            ui_color color{ 1.0f, 1.0f, 1.0f, 1.0f };
            ui_color color_right{ 1.0f, 1.0f, 1.0f, 1.0f };
            bool selected = false;
            // Purely cosmetic state that has no getter in Arma (select
            // colours, picture colours, ...). Kept so setters are not lost.
            std::unordered_map<std::string, ::sqf::runtime::value> extra;
        };

        struct ui_tree_node
        {
            ui_item item;
            bool expanded = false;
            std::vector<ui_tree_node> children;
        };

        class ui_display;

        class ui_control : public std::enable_shared_from_this<ui_control>, public ::sqf::runtime::value_scope
        {
        public:
            size_t uid = 0;
            int idc = -1;
            int type = 0;
            int style = 0;
            std::string class_name;
            ::sqf::runtime::config config;

            std::weak_ptr<ui_display> display;
            std::weak_ptr<ui_control> group;
            std::vector<std::shared_ptr<ui_control>> children;

            std::string text;
            // Set by ctrlSetStructuredText, dropped by ctrlSetText: whichever
            // ran last is what the text metrics measure.
            std::optional<std::string> structured_text;
            std::string tooltip;
            std::string font;
            std::string action;
            bool has_action = false;

            // ctrlSetPosition/ctrlSetFade/ctrlSetScale write the pending
            // values, ctrlCommit copies them over the committed ones (there is
            // no animation, so a commit of any duration completes at once).
            ui_rect position{ 0.0f, 0.0f, 0.0f, 0.0f };
            ui_rect position_committed{ 0.0f, 0.0f, 0.0f, 0.0f };
            float fade = 0.0f;
            float fade_committed = 0.0f;
            float scale = 1.0f;
            float scale_committed = 1.0f;

            bool shown = true;
            bool enabled = true;

            ui_color color_text{ 1.0f, 1.0f, 1.0f, 1.0f };
            ui_color color_background{ 0.0f, 0.0f, 0.0f, 0.0f };
            ui_color color_foreground{ 1.0f, 1.0f, 1.0f, 1.0f };
            ui_color color_active{ 1.0f, 1.0f, 1.0f, 1.0f };
            float font_height = 0.04f;

            // Listbox / combo / listnbox content. A listbox uses the first
            // cell of each row, a listnbox all of them - so the lb* commands
            // keep working on a listnbox the way Arma lets them.
            std::vector<std::vector<ui_item>> rows;
            int cursel = -1;
            std::vector<float> columns;

            ui_tree_node tree;
            std::vector<int> tree_cursel;

            float progress = 0.0f;
            float slider_position = 0.0f;
            float slider_min = 0.0f;
            float slider_max = 10.0f;
            float slider_line = 1.0f;
            float slider_page = 3.0f;
            bool checked = false;
            std::vector<bool> checked_states;

            // Map control view: world position shown at the control centre
            // and the zoom factor (fraction of the world height visible).
            float map_scale = 1.0f;
            std::array<float, 2> map_center{ 0.0f, 0.0f };
            std::vector<std::pair<float, std::array<float, 2>>> map_animations;

            std::unordered_map<std::string, ::sqf::runtime::value> extra;
        };

        class ui_display : public std::enable_shared_from_this<ui_display>, public ::sqf::runtime::value_scope
        {
        public:
            size_t uid = 0;
            int idd = -1;
            std::string class_name;
            ::sqf::runtime::config config;
            std::weak_ptr<ui_display> parent;
            bool dialog = false;
            bool builtin = false;
            bool title = false;
            // Set once closeDisplay/closeDialog/... closed it: its Unload
            // handlers are queued, so closing it again does nothing.
            bool closing = false;
            std::vector<std::shared_ptr<ui_control>> controls;
            std::weak_ptr<ui_control> focus;
        };

        // Per-runtime UI state. Created lazily through ui::storage(runtime),
        // which also creates the displays that always exist in a running
        // mission (46: mission display, 12: main map display with its map
        // control idc 51).
        class ui_storage : public ::sqf::runtime::runtime::datastorage
        {
        public:
            bool initialized = false;
            size_t next_uid = 1;
            // Creation order == z-order: the last entry is the topmost display.
            std::vector<std::shared_ptr<ui_display>> displays;
            // cutRsc/titleRsc resources, keyed by layer ("n:<number>",
            // "s:<name>" or "title").
            std::vector<std::pair<std::string, std::shared_ptr<ui_display>>> layers;
            std::unordered_map<std::string, std::string> layer_texts;

            bool map_visible = false;
            bool map_forced = false;
            bool map_shown = true;
            bool loading_screen = false;
            float loading_progress = 0.0f;
            std::string loading_text;
            bool user_input_disabled = false;
            std::array<float, 2> mouse_position{ 0.5f, 0.5f };
            bool cam_nvg = false;
            std::unordered_map<int, bool> cam_ti;
        };

        class d_display : public ::sqf::runtime::data
        {
        public:
            using data_type = ::sqf::types::t_display;
        private:
            std::weak_ptr<ui_display> m_value;
        protected:
            bool do_equals(std::shared_ptr<::sqf::runtime::data> other, bool invariant) const override
            {
                return value().get() == std::static_pointer_cast<d_display>(other)->value().get();
            }
        public:
            d_display() = default;
            d_display(std::weak_ptr<ui_display> value) : m_value(std::move(value)) {}

            std::string to_string_sqf() const override
            {
                auto display = value();
                if (!display) { return "No display"; }
                return "Display #" + std::to_string(display->idd);
            }
            std::string to_string() const override { return to_string_sqf(); }
            ::sqf::runtime::type type() const override { return data_type(); }
            std::size_t hash() const override { auto display = value(); return display ? std::hash<size_t>()(display->uid) : 0; }

            bool is_null() const { return m_value.expired(); }
            std::shared_ptr<ui_display> value() const { return m_value.lock(); }
        };

        class d_control : public ::sqf::runtime::data
        {
        public:
            using data_type = ::sqf::types::t_control;
        private:
            std::weak_ptr<ui_control> m_value;
        protected:
            bool do_equals(std::shared_ptr<::sqf::runtime::data> other, bool invariant) const override
            {
                return value().get() == std::static_pointer_cast<d_control>(other)->value().get();
            }
        public:
            d_control() = default;
            d_control(std::weak_ptr<ui_control> value) : m_value(std::move(value)) {}

            std::string to_string_sqf() const override
            {
                auto control = value();
                if (!control) { return "No control"; }
                return "Control #" + std::to_string(control->idc);
            }
            std::string to_string() const override { return to_string_sqf(); }
            ::sqf::runtime::type type() const override { return data_type(); }
            std::size_t hash() const override { auto control = value(); return control ? std::hash<size_t>()(control->uid) : 0; }

            bool is_null() const { return m_value.expired(); }
            std::shared_ptr<ui_control> value() const { return m_value.lock(); }
        };

        template<>
        inline std::shared_ptr<::sqf::runtime::data> to_data<std::shared_ptr<ui_display>>(std::shared_ptr<ui_display> value)
        {
            return std::make_shared<d_display>(value);
        }
        template<>
        inline std::shared_ptr<::sqf::runtime::data> to_data<std::shared_ptr<ui_control>>(std::shared_ptr<ui_control> value)
        {
            return std::make_shared<d_control>(value);
        }

        // Stable identity of a DISPLAY/CONTROL value for keyed registries
        // (event handlers): a per-runtime counter that is never reused, 0 for
        // null handles and for values of other types.
        inline size_t ui_identity(const ::sqf::runtime::value& value)
        {
            if (value.is<t_control>())
            {
                auto control = value.data<d_control>()->value();
                return control ? control->uid : 0;
            }
            if (value.is<t_display>())
            {
                auto display = value.data<d_display>()->value();
                return display ? display->uid : 0;
            }
            return 0;
        }
    }
}
