// Listbox (lb*), listnbox (lnb*), tree (tv*), progress bar, slider and
// checkbox commands. Content is plain per-control state, see d_ui.h.
#include "ui_common.h"

#include "../runtime/d_array.h"
#include "../runtime/d_boolean.h"
#include "../runtime/d_scalar.h"
#include "../runtime/d_string.h"
#include "../runtime/logging.h"
#include "../runtime/runtime.h"
#include "../runtime/sqfop.h"

#include <algorithm>
#include <functional>

namespace err = logmessage::runtime;
using namespace sqf::runtime;
using namespace sqf::types;
using namespace sqf::operators::ui;

namespace
{
    const std::string idc_note = " IDC syntax ([idc, ...]) acts on the topmost dialog.";

    template<ctrl_binary_fn F>
    void reg_binary(runtime& runtime, const std::string& name, sqf::runtime::type rtype, const std::string& description, bool idc_form = true)
    {
        using namespace sqf::runtime::sqfop;
        runtime.register_sqfop(binary(4, name, t_control(), rtype, description, binary_ctrl<F>));
        if (idc_form) { runtime.register_sqfop(unary(name, t_array(), description + idc_note, unary_idc_array<F>)); }
    }
    template<ctrl_unary_fn F>
    void reg_unary(runtime& runtime, const std::string& name, const std::string& description, bool idc_form = true)
    {
        using namespace sqf::runtime::sqfop;
        runtime.register_sqfop(unary(name, t_control(), description, unary_ctrl<F>));
        if (idc_form) { runtime.register_sqfop(unary(name, t_scalar(), description + " IDC syntax acts on the topmost dialog.", unary_idc<F>)); }
    }

    // ---- argument parsing ----------------------------------------------------------
    bool parse_index(runtime& runtime, value::cref val, int& index)
    {
        if (get_int(val, index)) { return true; }
        runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_scalar(), val.type()));
        return false;
    }
    // [index, payload]
    bool parse_index_payload(runtime& runtime, value::cref val, int& index, value& payload)
    {
        auto array = get_array(val);
        if (!array) { runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_array(), val.type())); return false; }
        if (array->size() != 2) { error_array_size(runtime, 2, array->size()); return false; }
        if (!get_int(array->at(0), index)) { error_element_type(runtime, 0, t_scalar(), array->at(0).type()); return false; }
        payload = array->at(1);
        return true;
    }
    // [row, column]
    bool parse_cell(runtime& runtime, value::cref val, int& row, int& column)
    {
        auto array = get_array(val);
        if (!array) { runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_array(), val.type())); return false; }
        if (array->size() != 2) { error_array_size(runtime, 2, array->size()); return false; }
        if (!get_int(array->at(0), row)) { error_element_type(runtime, 0, t_scalar(), array->at(0).type()); return false; }
        if (!get_int(array->at(1), column)) { error_element_type(runtime, 1, t_scalar(), array->at(1).type()); return false; }
        return true;
    }
    // [[row, column], payload]
    bool parse_cell_payload(runtime& runtime, value::cref val, int& row, int& column, value& payload)
    {
        auto array = get_array(val);
        if (!array) { runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_array(), val.type())); return false; }
        if (array->size() != 2) { error_array_size(runtime, 2, array->size()); return false; }
        if (!parse_cell(runtime, array->at(0), row, column)) { return false; }
        payload = array->at(1);
        return true;
    }
    bool parse_path(runtime& runtime, value::cref val, std::vector<int>& path)
    {
        auto array = get_array(val);
        if (!array) { runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_array(), val.type())); return false; }
        path.clear();
        for (size_t i = 0; i < array->size(); ++i)
        {
            int index = 0;
            if (!get_int(array->at(i), index)) { error_element_type(runtime, i, t_scalar(), array->at(i).type()); return false; }
            path.push_back(index);
        }
        return true;
    }
    // [[path], payload]
    bool parse_path_payload(runtime& runtime, value::cref val, std::vector<int>& path, value& payload)
    {
        auto array = get_array(val);
        if (!array) { runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_array(), val.type())); return false; }
        if (array->size() != 2) { error_array_size(runtime, 2, array->size()); return false; }
        if (!parse_path(runtime, array->at(0), path)) { return false; }
        payload = array->at(1);
        return true;
    }

    // Payload converters used by the field templates.
    bool payload_string(runtime& runtime, value::cref val, std::string& out)
    {
        if (get_string(val, out)) { return true; }
        runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_string(), val.type()));
        return false;
    }
    bool payload_number(runtime& runtime, value::cref val, float& out)
    {
        if (get_number(val, out)) { return true; }
        runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_scalar(), val.type()));
        return false;
    }

    // ---- rows / cells ----------------------------------------------------------------
    bool valid_row(const ctrl_ptr& control, int row) { return control && row >= 0 && row < static_cast<int>(control->rows.size()); }
    ui_item* lb_item(const ctrl_ptr& control, int row)
    {
        if (!valid_row(control, row)) { return nullptr; }
        auto& cells = control->rows[static_cast<size_t>(row)];
        if (cells.empty()) { cells.emplace_back(); }
        return &cells.front();
    }
    ui_item* lnb_cell(const ctrl_ptr& control, int row, int column, bool create)
    {
        if (!valid_row(control, row) || column < 0 || column > 255) { return nullptr; }
        auto& cells = control->rows[static_cast<size_t>(row)];
        if (column >= static_cast<int>(cells.size()))
        {
            if (!create) { return nullptr; }
            cells.resize(static_cast<size_t>(column) + 1);
        }
        return &cells[static_cast<size_t>(column)];
    }
    void erase_row(const ctrl_ptr& control, int row)
    {
        control->rows.erase(control->rows.begin() + row);
        if (control->cursel == row) { control->cursel = -1; }
        else if (control->cursel > row) { --control->cursel; }
    }
    value selection_value(const ctrl_ptr& control)
    {
        std::vector<value> result;
        for (size_t i = 0; i < control->rows.size(); ++i)
        {
            if (!control->rows[i].empty() && control->rows[i].front().selected) { result.emplace_back(static_cast<float>(i)); }
        }
        return result;
    }
    // lbSetCurSel / lnbSetCurSelRow: selects the row (or none for -1) and
    // fires LBSelChanged like Arma does when the selection changes.
    value select_row(runtime& runtime, const ctrl_ptr& control, int row)
    {
        if (row < -1 || row >= static_cast<int>(control->rows.size())) { row = -1; }
        const bool changed = control->cursel != row;
        control->cursel = row;
        for (size_t i = 0; i < control->rows.size(); ++i)
        {
            if (!control->rows[i].empty()) { control->rows[i].front().selected = static_cast<int>(i) == row; }
        }
        if (!changed) { return {}; }
        event_batch batch(runtime);
        batch.control_event(control, "LBSelChanged", std::vector<value>{ wrap(control), static_cast<float>(row), selection_value(control) });
        return batch.commit({});
    }
    template<typename Key>
    void sort_rows(const ctrl_ptr& control, bool reversed, Key key)
    {
        std::vector<std::pair<size_t, std::vector<ui_item>>> indexed;
        for (size_t i = 0; i < control->rows.size(); ++i) { indexed.emplace_back(i, std::move(control->rows[i])); }
        std::stable_sort(indexed.begin(), indexed.end(), [&](const auto& a, const auto& b)
        {
            return reversed ? key(b.second) < key(a.second) : key(a.second) < key(b.second);
        });
        const auto old_selected = control->cursel;
        control->rows.clear();
        control->cursel = -1;
        for (size_t i = 0; i < indexed.size(); ++i)
        {
            if (old_selected >= 0 && static_cast<int>(indexed[i].first) == old_selected) { control->cursel = static_cast<int>(i); }
            control->rows.push_back(std::move(indexed[i].second));
        }
    }
    std::string cell_text_key(const std::vector<ui_item>& cells, size_t column) { return column < cells.size() ? lower(cells[column].text) : std::string(); }
    float cell_value_key(const std::vector<ui_item>& cells, size_t column) { return column < cells.size() ? cells[column].value : 0.0f; }

    // ---- listbox -----------------------------------------------------------------------
    value lbadd_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return -1; }
        std::string text;
        if (!payload_string(runtime, right, text)) { return -1; }
        ui_item item;
        item.text = text;
        control->rows.push_back({ item });
        return static_cast<float>(control->rows.size() - 1);
    }
    value lbclear_impl(runtime& runtime, const ctrl_ptr& control)
    {
        if (control) { control->rows.clear(); control->cursel = -1; }
        return {};
    }
    value lbsize_impl(runtime& runtime, const ctrl_ptr& control) { return control ? static_cast<float>(control->rows.size()) : 0.0f; }
    value lbcursel_impl(runtime& runtime, const ctrl_ptr& control) { return control ? control->cursel : -1; }
    value lbsetcursel_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return {}; }
        int row = 0;
        if (!parse_index(runtime, right, row)) { return {}; }
        return select_row(runtime, control, row);
    }
    value lbdelete_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return {}; }
        int row = 0;
        if (!parse_index(runtime, right, row)) { return {}; }
        if (valid_row(control, row)) { erase_row(control, row); }
        return {};
    }
    value lbselection_impl(runtime& runtime, const ctrl_ptr& control) { return control ? selection_value(control) : value(std::vector<value>{}); }
    value lbsetselected_control_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto control = as_ctrl(left);
        if (!control) { return {}; }
        int row = 0;
        value payload;
        bool flag = false;
        if (!parse_index_payload(runtime, right, row, payload)) { return {}; }
        if (!get_bool(payload, flag)) { runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_boolean(), payload.type())); return {}; }
        if (auto item = lb_item(control, row)) { item->selected = flag; }
        return {};
    }
    value lbisselected_control_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        auto item = lb_item(as_ctrl(left), static_cast<int>(right.data<d_scalar, float>()));
        return item ? item->selected : false;
    }

    template<std::string ui_item::* Field>
    value lb_get_string(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        int row = 0;
        if (!control || !parse_index(runtime, right, row)) { return std::string(); }
        auto item = lb_item(control, row);
        return item ? item->*Field : std::string();
    }
    template<std::string ui_item::* Field>
    value lb_set_string(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return {}; }
        int row = 0;
        value payload;
        std::string text;
        if (!parse_index_payload(runtime, right, row, payload) || !payload_string(runtime, payload, text)) { return {}; }
        if (auto item = lb_item(control, row)) { item->*Field = text; }
        return {};
    }
    value lbvalue_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        int row = 0;
        if (!control || !parse_index(runtime, right, row)) { return 0.0f; }
        auto item = lb_item(control, row);
        return item ? item->value : 0.0f;
    }
    value lbsetvalue_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return {}; }
        int row = 0;
        value payload;
        float number = 0;
        if (!parse_index_payload(runtime, right, row, payload) || !payload_number(runtime, payload, number)) { return {}; }
        if (auto item = lb_item(control, row)) { item->value = number; }
        return {};
    }
    template<ui_color ui_item::* Field>
    value lb_get_color(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        int row = 0;
        if (!control || !parse_index(runtime, right, row)) { return color_value({ 0.0f, 0.0f, 0.0f, 0.0f }); }
        auto item = lb_item(control, row);
        return item ? color_value(item->*Field) : color_value({ 0.0f, 0.0f, 0.0f, 0.0f });
    }
    template<ui_color ui_item::* Field>
    value lb_set_color(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return {}; }
        int row = 0;
        value payload;
        ui_color color{};
        if (!parse_index_payload(runtime, right, row, payload) || !get_color(runtime, payload, color)) { return {}; }
        if (auto item = lb_item(control, row)) { item->*Field = color; }
        return {};
    }
    // Cosmetic per-row colours without getters: validated and remembered.
    value lb_set_cosmetic_color(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return {}; }
        int row = 0;
        value payload;
        ui_color color{};
        if (!parse_index_payload(runtime, right, row, payload) || !get_color(runtime, payload, color)) { return {}; }
        if (auto item = lb_item(control, row)) { item->extra["color"] = color_value(color); }
        return {};
    }
    value lbsort_impl(runtime& runtime, const ctrl_ptr& control)
    {
        if (control) { sort_rows(control, false, [](const std::vector<ui_item>& cells) { return cell_text_key(cells, 0); }); }
        return {};
    }
    value lbsort_array(runtime& runtime, value::cref right)
    {
        auto array = get_array(right);
        if (array->size() != 2) { error_array_size(runtime, 2, array->size()); return {}; }
        std::string order;
        if (!array->at(0).is<t_control>()) { error_element_type(runtime, 0, t_control(), array->at(0).type()); return {}; }
        if (!get_string(array->at(1), order)) { error_element_type(runtime, 1, t_string(), array->at(1).type()); return {}; }
        if (auto control = as_ctrl(array->at(0)))
        {
            sort_rows(control, iequals(order, "DESC"), [](const std::vector<ui_item>& cells) { return cell_text_key(cells, 0); });
        }
        return {};
    }
    value lbsortbyvalue_impl(runtime& runtime, const ctrl_ptr& control)
    {
        if (control) { sort_rows(control, false, [](const std::vector<ui_item>& cells) { return cell_value_key(cells, 0); }); }
        return {};
    }

    // ---- listnbox ----------------------------------------------------------------------
    value lnbaddrow_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return -1; }
        auto array = get_array(right);
        if (!array) { runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_array(), right.type())); return -1; }
        std::vector<ui_item> cells(std::max<size_t>(control->columns.size(), 1));
        for (size_t i = 0; i < array->size(); ++i)
        {
            std::string text;
            if (!get_string(array->at(i), text)) { error_element_type(runtime, i, t_string(), array->at(i).type()); return -1; }
            if (i >= cells.size()) { cells.resize(i + 1); }
            cells[i].text = text;
        }
        control->rows.push_back(std::move(cells));
        return static_cast<float>(control->rows.size() - 1);
    }
    value lnbsize_impl(runtime& runtime, const ctrl_ptr& control)
    {
        if (!control) { return std::vector<value>{ 0.0f, 0.0f }; }
        return std::vector<value>{ static_cast<float>(control->rows.size()), static_cast<float>(control->columns.size()) };
    }
    value lnbdeleterow_impl(runtime& runtime, const ctrl_ptr& control, value::cref right) { return lbdelete_impl(runtime, control, right); }
    template<std::string ui_item::* Field>
    value lnb_get_string(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        int row = 0, column = 0;
        if (!control || !parse_cell(runtime, right, row, column)) { return std::string(); }
        auto cell = lnb_cell(control, row, column, false);
        return cell ? cell->*Field : std::string();
    }
    template<std::string ui_item::* Field>
    value lnb_set_string(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return {}; }
        int row = 0, column = 0;
        value payload;
        std::string text;
        if (!parse_cell_payload(runtime, right, row, column, payload) || !payload_string(runtime, payload, text)) { return {}; }
        if (auto cell = lnb_cell(control, row, column, true)) { cell->*Field = text; }
        return {};
    }
    value lnbvalue_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        int row = 0, column = 0;
        if (!control || !parse_cell(runtime, right, row, column)) { return 0.0f; }
        auto cell = lnb_cell(control, row, column, false);
        return cell ? cell->value : 0.0f;
    }
    value lnbsetvalue_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return {}; }
        int row = 0, column = 0;
        value payload;
        float number = 0;
        if (!parse_cell_payload(runtime, right, row, column, payload) || !payload_number(runtime, payload, number)) { return {}; }
        if (auto cell = lnb_cell(control, row, column, true)) { cell->value = number; }
        return {};
    }
    template<ui_color ui_item::* Field>
    value lnb_get_color(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        int row = 0, column = 0;
        if (!control || !parse_cell(runtime, right, row, column)) { return color_value({ 0.0f, 0.0f, 0.0f, 0.0f }); }
        auto cell = lnb_cell(control, row, column, false);
        return cell ? color_value(cell->*Field) : color_value({ 0.0f, 0.0f, 0.0f, 0.0f });
    }
    template<ui_color ui_item::* Field>
    value lnb_set_color(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return {}; }
        int row = 0, column = 0;
        value payload;
        ui_color color{};
        if (!parse_cell_payload(runtime, right, row, column, payload) || !get_color(runtime, payload, color)) { return {}; }
        if (auto cell = lnb_cell(control, row, column, true)) { cell->*Field = color; }
        return {};
    }
    value lnb_set_cosmetic_color(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return {}; }
        int row = 0, column = 0;
        value payload;
        ui_color color{};
        if (!parse_cell_payload(runtime, right, row, column, payload) || !get_color(runtime, payload, color)) { return {}; }
        if (auto cell = lnb_cell(control, row, column, true)) { cell->extra["color"] = color_value(color); }
        return {};
    }
    value lnbsetcolumnspos_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return {}; }
        auto array = get_array(right);
        if (!array) { runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_array(), right.type())); return {}; }
        std::vector<float> columns;
        for (size_t i = 0; i < array->size(); ++i)
        {
            float position = 0;
            if (!get_number(array->at(i), position)) { error_element_type(runtime, i, t_scalar(), array->at(i).type()); return {}; }
            columns.push_back(position);
        }
        control->columns = columns;
        return {};
    }
    value lnbgetcolumnsposition_impl(runtime& runtime, const ctrl_ptr& control)
    {
        std::vector<value> result;
        if (control) { for (auto position : control->columns) { result.emplace_back(position); } }
        return result;
    }
    value lnbaddcolumn_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return -1; }
        float position = 0;
        if (!payload_number(runtime, right, position)) { return -1; }
        control->columns.push_back(position);
        return static_cast<float>(control->columns.size() - 1);
    }
    value lnbdeletecolumn_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return {}; }
        int column = 0;
        if (!parse_index(runtime, right, column)) { return {}; }
        if (column < 0 || column >= static_cast<int>(control->columns.size())) { return {}; }
        control->columns.erase(control->columns.begin() + column);
        for (auto& cells : control->rows) { if (column < static_cast<int>(cells.size())) { cells.erase(cells.begin() + column); } }
        return {};
    }
    // [column, reversed]
    bool parse_sort(runtime& runtime, value::cref right, int& column, bool& reversed)
    {
        auto array = get_array(right);
        if (!array) { runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_array(), right.type())); return false; }
        if (array->empty() || array->size() > 2) { error_array_size(runtime, 1, 2, array->size()); return false; }
        if (!get_int(array->at(0), column)) { error_element_type(runtime, 0, t_scalar(), array->at(0).type()); return false; }
        reversed = false;
        if (array->size() == 2 && !get_bool(array->at(1), reversed)) { error_element_type(runtime, 1, t_boolean(), array->at(1).type()); return false; }
        return column >= 0;
    }
    value lnbsort_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        int column = 0;
        bool reversed = false;
        if (!control || !parse_sort(runtime, right, column, reversed)) { return {}; }
        sort_rows(control, reversed, [column](const std::vector<ui_item>& cells) { return cell_text_key(cells, static_cast<size_t>(column)); });
        return {};
    }
    value lnbsortbyvalue_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        int column = 0;
        bool reversed = false;
        if (!control || !parse_sort(runtime, right, column, reversed)) { return {}; }
        sort_rows(control, reversed, [column](const std::vector<ui_item>& cells) { return cell_value_key(cells, static_cast<size_t>(column)); });
        return {};
    }

    // ---- tree ------------------------------------------------------------------------------
    ui_tree_node* tree_node(const ctrl_ptr& control, const std::vector<int>& path)
    {
        if (!control) { return nullptr; }
        ui_tree_node* node = &control->tree;
        for (auto index : path)
        {
            if (index < 0 || index >= static_cast<int>(node->children.size())) { return nullptr; }
            node = &node->children[static_cast<size_t>(index)];
        }
        return node;
    }
    value path_value(const std::vector<int>& path)
    {
        std::vector<value> result;
        for (auto index : path) { result.emplace_back(static_cast<float>(index)); }
        return result;
    }
    value tvadd_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return -1; }
        std::vector<int> path;
        value payload;
        std::string text;
        if (!parse_path_payload(runtime, right, path, payload) || !payload_string(runtime, payload, text)) { return -1; }
        auto parent = tree_node(control, path);
        if (!parent) { return -1; }
        ui_tree_node node;
        node.item.text = text;
        parent->children.push_back(std::move(node));
        return static_cast<float>(parent->children.size() - 1);
    }
    value tvcount_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        std::vector<int> path;
        if (!control || !parse_path(runtime, right, path)) { return 0.0f; }
        auto node = tree_node(control, path);
        return node ? static_cast<float>(node->children.size()) : 0.0f;
    }
    value tvdelete_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        std::vector<int> path;
        if (!control || !parse_path(runtime, right, path) || path.empty()) { return {}; }
        auto parent_path = path;
        parent_path.pop_back();
        auto parent = tree_node(control, parent_path);
        const int index = path.back();
        if (!parent || index < 0 || index >= static_cast<int>(parent->children.size())) { return {}; }
        parent->children.erase(parent->children.begin() + index);
        // A selection inside the deleted branch is gone.
        if (control->tree_cursel.size() >= path.size() && std::equal(path.begin(), path.end(), control->tree_cursel.begin()))
        {
            control->tree_cursel.clear();
        }
        return {};
    }
    value tvclear_impl(runtime& runtime, const ctrl_ptr& control)
    {
        if (control) { control->tree.children.clear(); control->tree_cursel.clear(); }
        return {};
    }
    template<std::string ui_item::* Field>
    value tv_get_string(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        std::vector<int> path;
        if (!control || !parse_path(runtime, right, path) || path.empty()) { return std::string(); }
        auto node = tree_node(control, path);
        return node ? node->item.*Field : std::string();
    }
    template<std::string ui_item::* Field>
    value tv_set_string(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return {}; }
        std::vector<int> path;
        value payload;
        std::string text;
        if (!parse_path_payload(runtime, right, path, payload) || !payload_string(runtime, payload, text) || path.empty()) { return {}; }
        if (auto node = tree_node(control, path)) { node->item.*Field = text; }
        return {};
    }
    value tvvalue_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        std::vector<int> path;
        if (!control || !parse_path(runtime, right, path) || path.empty()) { return 0.0f; }
        auto node = tree_node(control, path);
        return node ? node->item.value : 0.0f;
    }
    value tvsetvalue_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return {}; }
        std::vector<int> path;
        value payload;
        float number = 0;
        if (!parse_path_payload(runtime, right, path, payload) || !payload_number(runtime, payload, number) || path.empty()) { return {}; }
        if (auto node = tree_node(control, path)) { node->item.value = number; }
        return {};
    }
    value tv_set_cosmetic_color(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return {}; }
        std::vector<int> path;
        value payload;
        ui_color color{};
        if (!parse_path_payload(runtime, right, path, payload) || !get_color(runtime, payload, color) || path.empty()) { return {}; }
        if (auto node = tree_node(control, path)) { node->item.extra["color"] = color_value(color); }
        return {};
    }
    value tvcursel_impl(runtime& runtime, const ctrl_ptr& control)
    {
        return control ? path_value(control->tree_cursel) : value(std::vector<value>{});
    }
    value tvsetcursel_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        std::vector<int> path;
        if (!control || !parse_path(runtime, right, path)) { return {}; }
        if (!path.empty() && !tree_node(control, path)) { return {}; }
        if (control->tree_cursel == path) { return {}; }
        control->tree_cursel = path;
        event_batch batch(runtime);
        batch.control_event(control, "TreeSelChanged", std::vector<value>{ wrap(control), path_value(path) });
        return batch.commit({});
    }
    template<bool Expanded>
    value tvexpand_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        std::vector<int> path;
        if (!control || !parse_path(runtime, right, path)) { return {}; }
        if (auto node = tree_node(control, path)) { node->expanded = Expanded; }
        return {};
    }
    void set_expanded(ui_tree_node& node, bool expanded)
    {
        node.expanded = expanded;
        for (auto& child : node.children) { set_expanded(child, expanded); }
    }
    template<bool Expanded>
    value tvexpandall_impl(runtime& runtime, const ctrl_ptr& control)
    {
        if (control) { set_expanded(control->tree, Expanded); }
        return {};
    }
    template<bool ByValue>
    value tvsort_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        if (!control) { return {}; }
        std::vector<int> path;
        value payload;
        bool reversed = false;
        if (!parse_path_payload(runtime, right, path, payload)) { return {}; }
        if (!get_bool(payload, reversed)) { runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_boolean(), payload.type())); return {}; }
        auto node = tree_node(control, path);
        if (!node) { return {}; }
        std::stable_sort(node->children.begin(), node->children.end(), [reversed](const ui_tree_node& a, const ui_tree_node& b)
        {
            if constexpr (ByValue) { return reversed ? b.item.value < a.item.value : a.item.value < b.item.value; }
            else { return reversed ? lower(b.item.text) < lower(a.item.text) : lower(a.item.text) < lower(b.item.text); }
        });
        return {};
    }

    // ---- progress / slider / checkbox ---------------------------------------------------------
    value progressposition_control(runtime& runtime, value::cref right) { auto c = as_ctrl(right); return c ? c->progress : 0.0f; }
    value progresssetposition_control_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        if (auto control = as_ctrl(left)) { control->progress = std::clamp(right.data<d_scalar, float>(), 0.0f, 1.0f); }
        return {};
    }
    value sliderposition_impl(runtime& runtime, const ctrl_ptr& control) { return control ? control->slider_position : 0.0f; }
    value slidersetposition_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        float position = 0;
        if (!control || !payload_number(runtime, right, position)) { return {}; }
        control->slider_position = std::clamp(position, std::min(control->slider_min, control->slider_max), std::max(control->slider_min, control->slider_max));
        return {};
    }
    bool parse_pair(runtime& runtime, value::cref right, float& a, float& b)
    {
        auto array = get_array(right);
        if (!array) { runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_array(), right.type())); return false; }
        if (array->size() != 2) { error_array_size(runtime, 2, array->size()); return false; }
        if (!get_number(array->at(0), a)) { error_element_type(runtime, 0, t_scalar(), array->at(0).type()); return false; }
        if (!get_number(array->at(1), b)) { error_element_type(runtime, 1, t_scalar(), array->at(1).type()); return false; }
        return true;
    }
    value sliderrange_impl(runtime& runtime, const ctrl_ptr& control)
    {
        if (!control) { return std::vector<value>{ 0.0f, 0.0f }; }
        return std::vector<value>{ control->slider_min, control->slider_max };
    }
    value slidersetrange_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        float low = 0, high = 0;
        if (!control || !parse_pair(runtime, right, low, high)) { return {}; }
        control->slider_min = low;
        control->slider_max = high;
        control->slider_position = std::clamp(control->slider_position, std::min(low, high), std::max(low, high));
        return {};
    }
    value sliderspeed_impl(runtime& runtime, const ctrl_ptr& control)
    {
        if (!control) { return std::vector<value>{ 0.0f, 0.0f }; }
        return std::vector<value>{ control->slider_line, control->slider_page };
    }
    value slidersetspeed_impl(runtime& runtime, const ctrl_ptr& control, value::cref right)
    {
        float line = 0, page = 0;
        if (!control || !parse_pair(runtime, right, line, page)) { return {}; }
        control->slider_line = line;
        control->slider_page = page;
        return {};
    }
    value cbchecked_control(runtime& runtime, value::cref right) { auto c = as_ctrl(right); return c ? c->checked : false; }
    value cbsetchecked_control_bool(runtime& runtime, value::cref left, value::cref right)
    {
        if (auto control = as_ctrl(left)) { control->checked = right.data<d_boolean, bool>(); }
        return {};
    }
    value ctrlchecked_control_scalar(runtime& runtime, value::cref left, value::cref right)
    {
        auto control = as_ctrl(left);
        const int index = static_cast<int>(right.data<d_scalar, float>());
        if (!control || index < 0) { return false; }
        return index < static_cast<int>(control->checked_states.size()) ? static_cast<bool>(control->checked_states[static_cast<size_t>(index)]) : false;
    }
    value ctrlsetchecked_control_array(runtime& runtime, value::cref left, value::cref right)
    {
        auto control = as_ctrl(left);
        if (!control) { return {}; }
        int index = 0;
        value payload;
        bool flag = false;
        if (!parse_index_payload(runtime, right, index, payload)) { return {}; }
        if (!get_bool(payload, flag)) { runtime.__logmsg(err::TypeMissmatch(diag(runtime), t_boolean(), payload.type())); return {}; }
        if (index < 0 || index > 255) { return {}; }
        if (index >= static_cast<int>(control->checked_states.size())) { control->checked_states.resize(static_cast<size_t>(index) + 1, false); }
        control->checked_states[static_cast<size_t>(index)] = flag;
        return {};
    }
}

void sqf::operators::ui::ops_ui_lists(::sqf::runtime::runtime& runtime)
{
    using namespace sqf::runtime::sqfop;

    // listbox
    reg_binary<lbadd_impl>(runtime, "lbAdd", t_string(), "Adds a row with the given text to the listbox/combo and returns its index.");
    reg_unary<lbclear_impl>(runtime, "lbClear", "Removes all rows from the listbox.");
    reg_unary<lbsize_impl>(runtime, "lbSize", "Returns the number of rows of the listbox (or listnbox).");
    reg_unary<lbcursel_impl>(runtime, "lbCurSel", "Returns the selected row index, -1 if nothing is selected.");
    reg_binary<lbsetcursel_impl>(runtime, "lbSetCurSel", t_scalar(), "Selects the row (-1 deselects). Fires LBSelChanged when the selection changes, like Arma.");
    reg_binary<lbdelete_impl>(runtime, "lbDelete", t_scalar(), "Removes the row at the given index.");
    reg_unary<lbselection_impl>(runtime, "lbSelection", "Returns the indexes of the selected rows.", false);
    runtime.register_sqfop(binary(4, "lbSetSelected", t_control(), t_array(), "Marks the row as selected or not, [index, selected] (multi-selection listboxes).", lbsetselected_control_array));
    runtime.register_sqfop(binary(4, "lbIsSelected", t_control(), t_scalar(), "Returns whether the row is selected.", lbisselected_control_scalar));
    reg_binary<lb_get_string<&ui_item::text>>(runtime, "lbText", t_scalar(), "Returns the text of the row, \"\" for an invalid index.");
    reg_binary<lb_set_string<&ui_item::text>>(runtime, "lbSetText", t_array(), "Sets the text of the row, [index, text].");
    reg_binary<lb_get_string<&ui_item::text_right>>(runtime, "lbTextRight", t_scalar(), "Returns the right-aligned text of the row.");
    reg_binary<lb_set_string<&ui_item::text_right>>(runtime, "lbSetTextRight", t_array(), "Sets the right-aligned text of the row, [index, text].");
    reg_binary<lb_get_string<&ui_item::data>>(runtime, "lbData", t_scalar(), "Returns the data string of the row, \"\" for an invalid index.");
    reg_binary<lb_set_string<&ui_item::data>>(runtime, "lbSetData", t_array(), "Sets the data string of the row, [index, data].");
    reg_binary<lbvalue_impl>(runtime, "lbValue", t_scalar(), "Returns the value of the row, 0 for an invalid index.");
    reg_binary<lbsetvalue_impl>(runtime, "lbSetValue", t_array(), "Sets the value of the row, [index, value].");
    reg_binary<lb_get_string<&ui_item::picture>>(runtime, "lbPicture", t_scalar(), "Returns the picture of the row.");
    reg_binary<lb_set_string<&ui_item::picture>>(runtime, "lbSetPicture", t_array(), "Sets the picture of the row, [index, path].");
    reg_binary<lb_get_string<&ui_item::picture_right>>(runtime, "lbPictureRight", t_scalar(), "Returns the right picture of the row.");
    reg_binary<lb_set_string<&ui_item::picture_right>>(runtime, "lbSetPictureRight", t_array(), "Sets the right picture of the row, [index, path].");
    reg_binary<lb_get_string<&ui_item::tooltip>>(runtime, "lbTooltip", t_scalar(), "Returns the tooltip of the row.");
    reg_binary<lb_set_string<&ui_item::tooltip>>(runtime, "lbSetTooltip", t_array(), "Sets the tooltip of the row, [index, text].");
    reg_binary<lb_get_color<&ui_item::color>>(runtime, "lbColor", t_scalar(), "Returns the text colour of the row.");
    reg_binary<lb_set_color<&ui_item::color>>(runtime, "lbSetColor", t_array(), "Sets the text colour of the row, [index, colour].");
    reg_binary<lb_get_color<&ui_item::color_right>>(runtime, "lbColorRight", t_scalar(), "Returns the right text colour of the row.");
    reg_binary<lb_set_color<&ui_item::color_right>>(runtime, "lbSetColorRight", t_array(), "Sets the right text colour of the row, [index, colour].");
    for (auto name : { "lbSetSelectColor", "lbSetSelectColorRight", "lbSetPictureColor", "lbSetPictureColorSelected", "lbSetPictureColorDisabled",
        "lbSetPictureRightColor", "lbSetPictureRightColorSelected", "lbSetPictureRightColorDisabled" })
    {
        reg_binary<lb_set_cosmetic_color>(runtime, name, t_array(), "Sets a row colour, [index, colour]. Validated and stored; nothing is rendered in this headless engine.");
    }
    reg_unary<lbsort_impl>(runtime, "lbSort", "Sorts the rows by text, ascending (case-insensitive). The selection follows its row.");
    runtime.register_sqfop(unary("lbSort", t_array(), "Sorts the rows by text, [control, \"ASC\"|\"DESC\"].", lbsort_array));
    reg_unary<lbsortbyvalue_impl>(runtime, "lbSortByValue", "Sorts the rows by value, ascending. The selection follows its row.");

    // listnbox
    reg_binary<lnbaddrow_impl>(runtime, "lnbAddRow", t_array(), "Adds a row with one text per column and returns its index.");
    reg_unary<lbclear_impl>(runtime, "lnbClear", "Removes all rows from the listnbox.");
    reg_unary<lnbsize_impl>(runtime, "lnbSize", "Returns [rows, columns] of the listnbox.");
    reg_unary<lbcursel_impl>(runtime, "lnbCurSelRow", "Returns the selected row, -1 if nothing is selected.");
    reg_binary<lbsetcursel_impl>(runtime, "lnbSetCurSelRow", t_scalar(), "Selects the row (-1 deselects). Fires LBSelChanged when the selection changes.");
    reg_binary<lnbdeleterow_impl>(runtime, "lnbDeleteRow", t_scalar(), "Removes the row at the given index.");
    reg_binary<lnb_get_string<&ui_item::text>>(runtime, "lnbText", t_array(), "Returns the text of the cell [row, column].");
    reg_binary<lnb_set_string<&ui_item::text>>(runtime, "lnbSetText", t_array(), "Sets the text of a cell, [[row, column], text].");
    reg_binary<lnb_get_string<&ui_item::text_right>>(runtime, "lnbTextRight", t_array(), "Returns the right text of the cell [row, column].");
    reg_binary<lnb_set_string<&ui_item::text_right>>(runtime, "lnbSetTextRight", t_array(), "Sets the right text of a cell, [[row, column], text].");
    reg_binary<lnb_get_string<&ui_item::data>>(runtime, "lnbData", t_array(), "Returns the data of the cell [row, column].");
    reg_binary<lnb_set_string<&ui_item::data>>(runtime, "lnbSetData", t_array(), "Sets the data of a cell, [[row, column], data].");
    reg_binary<lnbvalue_impl>(runtime, "lnbValue", t_array(), "Returns the value of the cell [row, column].");
    reg_binary<lnbsetvalue_impl>(runtime, "lnbSetValue", t_array(), "Sets the value of a cell, [[row, column], value].");
    reg_binary<lnb_get_string<&ui_item::picture>>(runtime, "lnbPicture", t_array(), "Returns the picture of the cell [row, column].");
    reg_binary<lnb_set_string<&ui_item::picture>>(runtime, "lnbSetPicture", t_array(), "Sets the picture of a cell, [[row, column], path].");
    reg_binary<lnb_get_string<&ui_item::picture_right>>(runtime, "lnbPictureRight", t_array(), "Returns the right picture of the cell [row, column].");
    reg_binary<lnb_set_string<&ui_item::picture_right>>(runtime, "lnbSetPictureRight", t_array(), "Sets the right picture of a cell, [[row, column], path].");
    reg_binary<lnb_set_string<&ui_item::tooltip>>(runtime, "lnbSetTooltip", t_array(), "Sets the tooltip of a cell, [[row, column], text].");
    reg_binary<lnb_get_color<&ui_item::color>>(runtime, "lnbColor", t_array(), "Returns the text colour of the cell [row, column].");
    reg_binary<lnb_set_color<&ui_item::color>>(runtime, "lnbSetColor", t_array(), "Sets the text colour of a cell, [[row, column], colour].");
    reg_binary<lnb_get_color<&ui_item::color_right>>(runtime, "lnbColorRight", t_array(), "Returns the right text colour of the cell [row, column].");
    reg_binary<lnb_set_color<&ui_item::color_right>>(runtime, "lnbSetColorRight", t_array(), "Sets the right text colour of a cell, [[row, column], colour].");
    for (auto name : { "lnbSetPictureColor", "lnbSetPictureColorRight", "lnbSetPictureColorSelected", "lnbSetPictureColorSelectedRight" })
    {
        reg_binary<lnb_set_cosmetic_color>(runtime, name, t_array(), "Sets a cell picture colour, [[row, column], colour]. Validated and stored; nothing is rendered in this headless engine.");
    }
    reg_binary<lnbsetcolumnspos_impl>(runtime, "lnbSetColumnsPos", t_array(), "Sets the column positions; their count is the column count lnbSize reports.");
    reg_unary<lnbgetcolumnsposition_impl>(runtime, "lnbGetColumnsPosition", "Returns the column positions.");
    reg_binary<lnbaddcolumn_impl>(runtime, "lnbAddColumn", t_scalar(), "Adds a column at the given position and returns its index.");
    reg_binary<lnbdeletecolumn_impl>(runtime, "lnbDeleteColumn", t_scalar(), "Removes the column (and its cells).");
    reg_binary<lnbsort_impl>(runtime, "lnbSort", t_array(), "Sorts the rows by the text of a column, [column, reversed].");
    reg_binary<lnbsortbyvalue_impl>(runtime, "lnbSortByValue", t_array(), "Sorts the rows by the value of a column, [column, reversed].");

    // tree
    reg_binary<tvadd_impl>(runtime, "tvAdd", t_array(), "Adds a node below the node at path, [[path], text], and returns its index.");
    reg_binary<tvcount_impl>(runtime, "tvCount", t_array(), "Returns the number of children of the node at path ([] is the root).");
    reg_binary<tvdelete_impl>(runtime, "tvDelete", t_array(), "Removes the node at path with its children.");
    reg_unary<tvclear_impl>(runtime, "tvClear", "Removes all nodes.");
    reg_binary<tv_get_string<&ui_item::text>>(runtime, "tvText", t_array(), "Returns the text of the node at path.");
    reg_binary<tv_set_string<&ui_item::text>>(runtime, "tvSetText", t_array(), "Sets the text of a node, [[path], text].");
    reg_binary<tv_get_string<&ui_item::data>>(runtime, "tvData", t_array(), "Returns the data of the node at path.");
    reg_binary<tv_set_string<&ui_item::data>>(runtime, "tvSetData", t_array(), "Sets the data of a node, [[path], data].");
    reg_binary<tvvalue_impl>(runtime, "tvValue", t_array(), "Returns the value of the node at path.");
    reg_binary<tvsetvalue_impl>(runtime, "tvSetValue", t_array(), "Sets the value of a node, [[path], value].");
    reg_binary<tv_get_string<&ui_item::picture>>(runtime, "tvPicture", t_array(), "Returns the picture of the node at path.");
    reg_binary<tv_set_string<&ui_item::picture>>(runtime, "tvSetPicture", t_array(), "Sets the picture of a node, [[path], path].");
    reg_binary<tv_get_string<&ui_item::picture_right>>(runtime, "tvPictureRight", t_array(), "Returns the right picture of the node at path.");
    reg_binary<tv_set_string<&ui_item::picture_right>>(runtime, "tvSetPictureRight", t_array(), "Sets the right picture of a node, [[path], path].");
    reg_binary<tv_get_string<&ui_item::tooltip>>(runtime, "tvTooltip", t_array(), "Returns the tooltip of the node at path.");
    reg_binary<tv_set_string<&ui_item::tooltip>>(runtime, "tvSetTooltip", t_array(), "Sets the tooltip of a node, [[path], text].");
    for (auto name : { "tvSetColor", "tvSetSelectColor", "tvSetPictureColor", "tvSetPictureColorSelected", "tvSetPictureColorDisabled",
        "tvSetPictureRightColor", "tvSetPictureRightColorSelected", "tvSetPictureRightColorDisabled" })
    {
        reg_binary<tv_set_cosmetic_color>(runtime, name, t_array(), "Sets a node colour, [[path], colour]. Validated and stored; nothing is rendered in this headless engine.");
    }
    reg_unary<tvcursel_impl>(runtime, "tvCurSel", "Returns the path of the selected node, [] if none.");
    reg_binary<tvsetcursel_impl>(runtime, "tvSetCurSel", t_array(), "Selects the node at path ([] deselects). Fires TreeSelChanged when the selection changes.");
    reg_binary<tvexpand_impl<true>>(runtime, "tvExpand", t_array(), "Expands the node at path (state only, nothing is rendered).");
    reg_binary<tvexpand_impl<false>>(runtime, "tvCollapse", t_array(), "Collapses the node at path (state only, nothing is rendered).");
    reg_unary<tvexpandall_impl<true>>(runtime, "tvExpandAll", "Expands all nodes (state only, nothing is rendered).", false);
    reg_unary<tvexpandall_impl<false>>(runtime, "tvCollapseAll", "Collapses all nodes (state only, nothing is rendered).", false);
    reg_binary<tvsort_impl<false>>(runtime, "tvSort", t_array(), "Sorts the children of the node by text, [[path], reversed].");
    reg_binary<tvsort_impl<true>>(runtime, "tvSortByValue", t_array(), "Sorts the children of the node by value, [[path], reversed].");

    // progress bar, slider, checkbox
    runtime.register_sqfop(unary("progressPosition", t_control(), "Returns the position (0..1) of the progress bar.", progressposition_control));
    runtime.register_sqfop(binary(4, "progressSetPosition", t_control(), t_scalar(), "Sets the position of the progress bar, clamped to 0..1.", progresssetposition_control_scalar));
    reg_unary<sliderposition_impl>(runtime, "sliderPosition", "Returns the slider position.");
    reg_binary<slidersetposition_impl>(runtime, "sliderSetPosition", t_scalar(), "Sets the slider position, clamped to its range.");
    reg_unary<sliderrange_impl>(runtime, "sliderRange", "Returns the slider range [min, max] (default [0, 10]).");
    reg_binary<slidersetrange_impl>(runtime, "sliderSetRange", t_array(), "Sets the slider range, [min, max].");
    reg_unary<sliderspeed_impl>(runtime, "sliderSpeed", "Returns the slider speed [line, page].");
    reg_binary<slidersetspeed_impl>(runtime, "sliderSetSpeed", t_array(), "Sets the slider speed, [line, page].");
    runtime.register_sqfop(unary("cbChecked", t_control(), "Returns whether the checkbox is checked.", cbchecked_control));
    runtime.register_sqfop(binary(4, "cbSetChecked", t_control(), t_boolean(), "Checks or unchecks the checkbox.", cbsetchecked_control_bool));
    runtime.register_sqfop(unary("ctrlChecked", t_control(), "Returns whether the checkbox is checked.", cbchecked_control));
    runtime.register_sqfop(binary(4, "ctrlChecked", t_control(), t_scalar(), "Returns whether the checkbox at the index of a checkboxes control is checked.", ctrlchecked_control_scalar));
    runtime.register_sqfop(binary(4, "ctrlSetChecked", t_control(), t_boolean(), "Checks or unchecks the checkbox.", cbsetchecked_control_bool));
    runtime.register_sqfop(binary(4, "ctrlSetChecked", t_control(), t_array(), "Checks or unchecks the checkbox at an index of a checkboxes control, [index, checked].", ctrlsetchecked_control_array));
}
