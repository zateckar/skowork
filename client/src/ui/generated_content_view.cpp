#include "ui/generated_content_view.h"

#include <string>

#include "ui/richtext.h"
#include "ui/text16.h"

namespace wb::ui {
namespace {

// Segoe Fluent Icons used only here.
constexpr char16_t kRing = 0xEA3A, kCompleted = 0xE930;

std::u16string field(const json& j, const char* key) { return to_utf16(jstr(j, key)); }

// A component's frame: a group named by its label, with the label as a heading 6 DIP above the content
// (improve-chat-content D2).
Box* frame_of(Ui& ui, Node& parent, const json& c) {
    auto* box = parent.emplace<Box>(jstr(c, "id"));
    box->role = Role::group;
    box->name = field(c, "label");
    box->gap = 6;
    auto* heading = box->emplace<Label>(ui, box->name, TextStyle::body_strong, Paint::text, true, box->automation_id() + "-label");
    heading->role = Role::heading;
    return box;
}

void citations_of(Ui& ui, Node& parent, const json& j, const GeneratedCitationResolver& resolver, const std::string& prefix) {
    if (j.contains("citations")) add_generated_citations(ui, parent, j["citations"], resolver, prefix);
}

Label* glyph(Node& parent, Ui& ui, char16_t g, Paint color) {
    auto* l = parent.emplace<Label>(ui, std::u16string(1, g), TextStyle::icon, color, false);
    l->role = Role::none;  // decorative: the row's name says the same
    return l;
}

Box* list_of(Node& parent, const std::string& id, const std::u16string& name) {
    auto* list = parent.emplace<Box>(id + "-items");
    list->role = Role::list;
    list->name = name;
    list->gap = 2;
    return list;
}

// A list entry: one-line entries are 28 DIP high whether or not they are links (D2).
void shape_row(Box& row) {
    row.axis = Axis::row;
    row.gap = 10;
    row.role = Role::list_item;
    row.padding = Insets{4, 6, 4, 6};
    row.min_h = 28;
}

Box* row_of(Node& list, const std::string& id, size_t i) {
    auto* row = list.emplace<Box>(id + "-item-" + std::to_string(i));
    shape_row(*row);
    return row;
}

// A task row with a link is the link (D3): click, Enter or Space opens it, hover shows it.
class LinkRow : public Box {
public:
    LinkRow(std::string id, std::function<void()> open) : Box(std::move(id)), open_(std::move(open)) {
        shape_row(*this);
        role = Role::link;
        focusable = true;
    }
    bool can_invoke() const override { return enabled; }
    void invoke() override {
        if (open_) open_();
    }
    void draw(Canvas& c) override {
        if (pressed_) c.round(frame(), 4, Paint::text, Paint::none, 0.12f);
        else if (hovered_) c.round(frame(), 4, Paint::text, Paint::none, 0.06f);
    }

private:
    std::function<void()> open_;
};

// Long lists show their first 8 entries and "Show N more" (D4).
constexpr size_t kListLimit = 10, kListShown = 8;
void list_items(Ui& ui, Box& list, size_t count, const std::function<void(Box&, size_t)>& add) {
    const size_t first = count > kListLimit ? kListShown : count;
    for (size_t i = 0; i < first; ++i) add(list, i);
    if (first == count) return;
    auto* more = list.emplace<Button>(ui, list.automation_id() + "-more",
                                      ui.strings.get("generated.list.more", {{"count", to_utf16(std::to_string(count - first))}}),
                                      Button::Kind::subtle);
    more->padding = Insets::xy(6, 5);  // its text in line with the rows' text
    more->on_click = [&list, more, first, count, add] {
        // Removing the button destroys this lambda: copy what is needed first.
        Box* const target = &list;
        const auto build = add;
        const size_t from = first, to = count;
        auto gone = target->remove(more);
        for (size_t i = from; i < to; ++i) build(*target, i);
        target->relayout();
        target->invalidate();
        // `gone` (the button and this lambda) is destroyed when this scope ends, after the last use of a capture.
    };
}

void markdown(Ui& ui, Node& parent, const json& c, const GeneratedCitationResolver& resolver) {
    auto* box = frame_of(ui, parent, c);
    box->emplace<MarkdownView>(ui, box->name, box->automation_id() + "-content")->set_markdown(jstr(c, "content"));
    citations_of(ui, *box, c, resolver, box->automation_id());
}

void facts(Ui& ui, Node& parent, const json& c, const GeneratedCitationResolver& resolver) {
    auto* box = frame_of(ui, parent, c);
    citations_of(ui, *box, c, resolver, box->automation_id());
    auto* list = list_of(*box, box->automation_id(), box->name);
    const json items = c["items"];
    const std::string id = box->automation_id();
    list_items(ui, *list, items.size(), [&ui, items, id, resolver](Box& l, size_t i) {
        const auto label = field(items[i], "label"), value = field(items[i], "value");
        auto* row = row_of(l, id, i);
        row->gap = 12;
        row->padding.left = row->padding.right = 0;
        row->name = label + u": " + value;
        auto* lb = row->emplace<Label>(ui, label, TextStyle::body, Paint::text_secondary, true);
        lb->width = Sizing::fixed;
        lb->fixed_w = 140;
        auto* cell = row->emplace<Box>();
        cell->emplace<Label>(ui, value, TextStyle::body, Paint::text, true);
        citations_of(ui, *cell, items[i], resolver, row->automation_id());
    });
}

void callout(Ui& ui, Node& parent, const json& c, const GeneratedCitationResolver& resolver) {
    const auto tone = jstr(c, "tone");
    Paint fill = Paint::info_background, color = Paint::info;
    char16_t g = icon::info;
    if (tone == "success") fill = Paint::accent_surface, color = Paint::success, g = kCompleted;
    else if (tone == "warning") fill = Paint::warning_background, color = Paint::warning, g = icon::warning;
    else if (tone == "danger") fill = Paint::error_background, color = Paint::error, g = icon::error;
    auto* box = parent.emplace<Box>(jstr(c, "id"), fill, 6);
    box->axis = Axis::row;
    box->padding = Insets::all(10);
    box->gap = 10;
    box->role = Role::group;
    box->name = ui.strings.get("generated.callout." + (tone.empty() ? std::string("info") : tone)) + u": " + field(c, "label");
    glyph(*box, ui, g, color);
    auto* body = box->emplace<Box>();
    body->gap = 2;
    auto* heading = body->emplace<Label>(ui, field(c, "label"), TextStyle::body_strong, Paint::text, true, box->automation_id() + "-label");
    heading->role = Role::heading;
    body->emplace<MarkdownView>(ui, box->name, box->automation_id() + "-content")->set_markdown(jstr(c, "content"));
    citations_of(ui, *body, c, resolver, box->automation_id());
}

void timeline(Ui& ui, Node& parent, const json& c, const GeneratedCitationResolver& resolver) {
    auto* box = frame_of(ui, parent, c);
    citations_of(ui, *box, c, resolver, box->automation_id());
    auto* list = list_of(*box, box->automation_id(), box->name);
    const json items = c["items"];
    const std::string id = box->automation_id();
    list_items(ui, *list, items.size(), [&ui, items, id, resolver](Box& l, size_t i) {
        const auto& item = items[i];
        auto* row = row_of(l, id, i);
        row->padding.left = row->padding.right = 0;
        const auto time = field(item, "time"), title = field(item, "title"), detail = field(item, "detail"), tag = field(item, "tag");
        row->name = time + u" " + title + (tag.empty() ? u"" : u", " + tag) + (detail.empty() ? u"" : u". " + detail);
        auto* t = row->emplace<Label>(ui, time, TextStyle::body, Paint::text_secondary, true);
        t->width = Sizing::fixed;
        t->fixed_w = 84;
        auto* text = row->emplace<Box>();
        text->gap = 1;
        text->emplace<Label>(ui, title, TextStyle::body, Paint::text, true);
        if (!detail.empty()) text->emplace<Label>(ui, detail, TextStyle::caption, Paint::text_secondary, true);
        citations_of(ui, *text, item, resolver, row->automation_id());
        if (!tag.empty()) row->emplace<Badge>(ui, tag, Paint::surface_alt, Paint::text_secondary);
    });
}

// Tasks (improve-chat-content D3): a mark only for a state, the detail and owner under the title, the due date as a
// badge, and the whole row as the link when the task has one.
void tasks(Ui& ui, Node& parent, const json& c, const GeneratedCitationResolver& resolver) {
    auto* box = frame_of(ui, parent, c);
    citations_of(ui, *box, c, resolver, box->automation_id());
    auto* list = list_of(*box, box->automation_id(), box->name);
    const json items = c["items"];
    bool marks = false;
    for (const auto& item : items) marks = marks || item.contains("state");
    const std::string id = box->automation_id();
    list_items(ui, *list, items.size(), [&ui, items, id, resolver, marks](Box& l, size_t i) {
        const auto& item = items[i];
        const std::string link = jstr(item, "link");
        const std::string rid = id + "-item-" + std::to_string(i);
        Box* row = nullptr;
        if (link.empty()) row = row_of(l, id, i);
        else row = l.emplace<LinkRow>(rid, [&ui, link] {
            if (ui.open_route) ui.open_route(link);
        });
        const std::string state = jstr(item, "state");
        const auto title = field(item, "title"), owner = field(item, "owner"), due = field(item, "due"), detail = field(item, "detail");
        row->name = title;
        if (!state.empty()) row->name += u", " + ui.strings.get("generated.task." + state);
        if (!owner.empty()) row->name += u", " + ui.strings.get("generated.task.owner", {{"owner", owner}});
        if (!due.empty()) row->name += u", " + ui.strings.get("generated.task.due", {{"due", due}});
        if (!detail.empty()) row->name += u". " + detail;
        if (!link.empty()) row->help = to_utf16(link);
        const bool done = state == "done", overdue = state == "overdue";
        if (!state.empty())
            glyph(*row, ui, done ? kCompleted : overdue ? icon::warning : kRing,
                  done ? Paint::success : overdue ? Paint::warning : Paint::text_secondary);
        else if (marks) {
            auto* spacer = row->emplace<Box>();  // keeps the text in line with the marked rows
            spacer->width = Sizing::fixed;
            spacer->fixed_w = 16;
        }
        auto* text = row->emplace<Box>();
        text->gap = 1;
        text->emplace<Label>(ui, title, TextStyle::body, done ? Paint::text_secondary : Paint::text, true);
        if (!detail.empty()) text->emplace<Label>(ui, detail, TextStyle::caption, Paint::text_secondary, true);
        if (!owner.empty()) text->emplace<Label>(ui, owner, TextStyle::caption, Paint::text_secondary, true);
        citations_of(ui, *text, item, resolver, row->automation_id());
        if (!due.empty())
            row->emplace<Badge>(ui, due, overdue ? Paint::warning_background : Paint::surface_alt,
                                overdue ? Paint::warning : Paint::text_secondary);
        if (!link.empty()) glyph(*row, ui, icon::chevron_right, Paint::text_secondary);
    });
}

std::u16string joined(const json& names) {
    std::u16string out;
    if (!names.is_array()) return out;
    for (const auto& n : names) {
        if (!n.is_string()) continue;
        if (!out.empty()) out += u", ";
        out += to_utf16(n.get_ref<const std::string&>());
    }
    return out;
}

void draft(Ui& ui, Node& parent, const json& c, const GeneratedCitationResolver& resolver) {
    auto* box = parent.emplace<Box>(jstr(c, "id"), Paint::surface_alt, 6, Paint::border);
    box->role = Role::group;
    box->name = field(c, "label");
    box->padding = Insets::all(10);
    box->gap = 6;
    auto* top = box->emplace<Box>();
    top->axis = Axis::row;
    top->gap = 8;
    auto* heading = top->emplace<Label>(ui, box->name, TextStyle::body_strong, Paint::text, true, box->automation_id() + "-label");
    heading->role = Role::heading;
    const auto body = field(c, "body");
    auto* copy = top->emplace<Button>(ui, box->automation_id() + "-copy", ui.strings.get("generated.draft.copy"),
                                      Button::Kind::standard, icon::copy);
    copy->name = ui.strings.get("generated.draft.copy_name", {{"label", box->name}});
    copy->on_click = [&ui, body] {
        if (ui.copy_text) ui.copy_text(body);
        if (ui.announce) ui.announce(ui.strings.get("generated.draft.copied"));
    };
    std::u16string meta;
    const auto part = [&meta](std::u16string text) {
        if (text.empty()) return;
        if (!meta.empty()) meta += u" · ";
        meta += text;
    };
    if (const auto to = joined(c.value("to", json::array())); !to.empty()) part(ui.strings.get("generated.draft.to", {{"names", to}}));
    if (const auto cc = joined(c.value("cc", json::array())); !cc.empty()) part(ui.strings.get("generated.draft.cc", {{"names", cc}}));
    if (const auto subject = field(c, "subject"); !subject.empty()) part(ui.strings.get("generated.draft.subject", {{"subject", subject}}));
    if (!meta.empty()) box->emplace<Label>(ui, meta, TextStyle::caption, Paint::text_secondary, true, box->automation_id() + "-meta");
    box->emplace<MarkdownView>(ui, box->name, box->automation_id() + "-body")->set_plain(body);
    citations_of(ui, *box, c, resolver, box->automation_id());
}

}  // namespace

bool is_generated_display_component(const std::string& type) {
    return type == "markdown" || type == "facts" || type == "callout" || type == "timeline" || type == "tasks" || type == "draft";
}

void add_generated_display_component(Ui& ui, Node& parent, const json& component, const GeneratedCitationResolver& resolver) {
    const auto type = jstr(component, "type");
    if (type == "markdown") markdown(ui, parent, component, resolver);
    else if (type == "facts") facts(ui, parent, component, resolver);
    else if (type == "callout") callout(ui, parent, component, resolver);
    else if (type == "timeline") timeline(ui, parent, component, resolver);
    else if (type == "tasks") tasks(ui, parent, component, resolver);
    else if (type == "draft") draft(ui, parent, component, resolver);
}

std::u16string generated_template_name(Ui& ui, const json& surface) {
    // improve-chat-content D1: no visible header; the template's name and the title name the surface instead.
    const std::string kind = jstr(surface, "template");
    std::u16string out = kind.empty() ? std::u16string{} : ui.strings.get("generated.template." + kind);
    if (const auto title = field(surface, "title"); !title.empty()) out += (out.empty() ? u"" : u", ") + title;
    return out;
}

}  // namespace wb::ui
