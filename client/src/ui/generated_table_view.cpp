#include "ui/generated_table_view.h"

#include "ui/text16.h"
#include "ui/textfield.h"

namespace wb::ui {
namespace {
std::u16string display_cell(const json& value) {
    if (value.is_string()) return to_utf16(value.get_ref<const std::string&>());
    return to_utf16(jstr(value, "text"));
}

// A number as people write it: digits with spaces, commas, dots, a sign, % or a currency (improve-chat-content D5).
bool numeric(const std::string& s) {
    bool digit = false;
    std::string rest = s;
    for (const char* unit : {"EUR", "CZK", "USD", "Kč", "€", "$", "%", "h"})
        if (rest.size() > std::string(unit).size() && rest.ends_with(unit)) rest.resize(rest.size() - std::string(unit).size());
    for (unsigned char c : rest) {
        if (c >= '0' && c <= '9') digit = true;
        else if (c != ' ' && c != ',' && c != '.' && c != '-' && c != '+' && c != 0xC2 && c != 0xA0) return false;
    }
    return digit;
}

// The horizontal inset of every header and body cell: the subtle header button's own padding.
constexpr float kCellInset = 12;
constexpr size_t kFilterRows = 10;
}  // namespace

GeneratedTableView::GeneratedTableView(Ui& ui, json table, std::shared_ptr<GeneratedTableState> state,
                                       std::function<void()> changed, GeneratedCitationResolver resolver)
    : Box(jstr(table, "id"), Paint::surface, 6, Paint::border), ui_(ui), table_(std::move(table)),
      state_(state ? std::move(state) : std::make_shared<GeneratedTableState>()), changed_(std::move(changed)),
      resolver_(std::move(resolver)) {
    role = Role::group;
    name = to_utf16(jstr(table_, "label"));
    padding = Insets::all(8);
    gap = 6;
    emplace<Label>(ui_, name, TextStyle::body_strong);
    if (table_.contains("citations")) add_generated_citations(ui_, *this, table_["citations"], resolver_, automation_id());
    // The filter only helps a long table (improve-chat-content D5).
    if (table_["rows"].size() > kFilterRows) {
        TextField::Options options;
        options.max_length = 1024;  // At most 4096 UTF-8 bytes when the user enters Unicode.
        auto* filter = emplace<TextField>(ui_, automation_id() + "-filter", ui_.strings.get("generated.table.filter"), options);
        filter->set_text(to_utf16(state_->filter));
        filter->on_change = [this, filter] {
            state_->filter = to_utf8(filter->text());
            refresh_rows();
            auto notify_change = changed_;
            if (notify_change) notify_change();
        };
    }
    const auto& columns = table_["columns"];
    // A column whose non-empty cells are all numbers is right-aligned, header included.
    right_.assign(columns.size(), false);
    for (size_t col = 0; col < columns.size(); ++col) {
        bool any = false, all = true;
        for (const auto& row : table_["rows"]) {
            const std::string text = to_utf8(display_cell(row[col]));
            if (text.empty()) continue;
            any = true;
            all = all && numeric(text);
        }
        right_[col] = any && all;
    }
    auto* header = emplace<Box>();
    header->axis = Axis::row;
    header->gap = 4;
    for (size_t i = 0; i < columns.size(); ++i) {
        const auto label = to_utf16(columns[i].get_ref<const std::string&>());
        auto* cell = header->emplace<Box>();
        cell->axis = Axis::row;
        cell->wraps = true;
        cell->align_end = right_[i];
        auto* button = cell->emplace<Button>(ui_, automation_id() + "-sort-" + std::to_string(i), label, Button::Kind::subtle);
        button->width = Sizing::fit;
        headers_.push_back(button);
        button->on_click = [this, i] {
            if (state_->sort_column && *state_->sort_column == i) state_->descending = !state_->descending;
            else { state_->sort_column = i; state_->descending = false; }
            refresh_headers();
            refresh_rows();
            auto notify_change = changed_;
            if (notify_change) notify_change();
        };
    }
    rows_ = emplace<Box>();
    rows_->gap = 0;
    refresh_headers();
    refresh_rows();
}

void GeneratedTableView::refresh_headers() {
    const auto& columns = table_["columns"];
    for (size_t i = 0; i < headers_.size(); ++i) {
        const auto label = to_utf16(columns[i].get_ref<const std::string&>());
        const bool active = state_->sort_column && *state_->sort_column == i;
        headers_[i]->set_label(label + (active ? (state_->descending ? u" ↓" : u" ↑") : u""));
        const char* key = !active ? "generated.table.sort" :
            (state_->descending ? "generated.table.sort_descending" : "generated.table.sort_ascending");
        headers_[i]->name = ui_.strings.get(key, {{"column", label}});
    }
}

void GeneratedTableView::refresh_rows() {
    rows_->clear_children();
    const auto& rows = table_["rows"];
    for (size_t i : generated_table_rows(table_, *state_)) {
        // Rows are separated by a line, as in Markdown tables (D5).
        auto* line = rows_->emplace<Box>(std::string(), Paint::border);
        line->height = Sizing::fixed;
        line->fixed_h = 1;
        auto* row = rows_->emplace<Box>();
        row->axis = Axis::row;
        row->gap = 4;
        row->padding.top = row->padding.bottom = 5;
        size_t column = 0;
        for (const auto& cell : rows[i]) {
            const auto value = display_cell(cell);
            auto* container = row->emplace<Box>();
            const bool right = column < right_.size() && right_[column];
            if (right) {
                container->axis = Axis::row;
                container->wraps = true;
                container->align_end = true;
            }
            const bool has_refs = cell.is_object() && cell.contains("citations") && !cell["citations"].empty();
            auto* label = container->emplace<Label>(ui_, value, TextStyle::body, Paint::text, !right);
            if (right) label->padding.right = kCellInset;
            else label->padding.left = kCellInset;
            label->name = to_utf16(table_["columns"][column].get_ref<const std::string&>()) + u": " + value;
            if (has_refs) add_generated_citations(ui_, *container, cell["citations"], resolver_,
                                                  automation_id() + "-row-" + std::to_string(i) + "-cell-" + std::to_string(column));
            ++column;
        }
    }
    rows_->relayout();
}

}  // namespace wb::ui
