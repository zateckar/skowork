// The Knowledge view (client/knowledge-graph Knowledge View, Knowledge Notes, Knowledge Curation, Sharing Knowledge Items;
// add-knowledge-sharing design D4; improve-knowledge-view D1-D6): the search field and the Add menu (import documents
// through the system Open dialog, a folder through the folder picker, a new note), Source tabs with counts, a list pane
// with two-line rows or the search results, and a reader with the open item, its actions, a More menu and collapsed
// Details, the note editor, or Manage imports. Sharing asks first, showing the title, size and the Groups to choose from.
// The workspace (task 10.1): the sections Sources, Knowledge, Review and Sharing; readers for a fact with its evidence,
// an entity, a review with its decisions and a change report; a jump bar in the item reader; and Back through the
// readers opened from one another.
#include "base/strings.h"
#include "platform/win.h"
#include "shell/format.h"
#include "shell/shell.h"
#include "shell/widgets.h"
#include "ui/text16.h"
#include "ui/textfield.h"

#include <algorithm>
#include <set>
#include <utility>

namespace wb::shell {

using ui::Node;
using ui::Paint;
using ui::Sizing;
using ui::TextStyle;

namespace {

const char* const kTabs[] = {"files", "notes", "threads", "mail", "calendar", "meetings", "teams"};

// A tab (Selected Tabs, improve-plain-information D6): the chosen one is drawn with an accent underline and is
// selected for UI Automation.
class TabButton : public ui::Button {
public:
    TabButton(ui::Ui& ui, std::string id, std::u16string label, bool selected)
        : Button(ui, std::move(id), std::move(label), Kind::subtle), selected_(selected) {
        role = ui::Role::list_item;
        width = Sizing::fit;
        if (selected_) text_style_ = TextStyle::body_strong;
    }
    int selected_state() const override { return selected_ ? 1 : 0; }
    void select() override { invoke(); }
    void draw(ui::Canvas& c) override {
        Button::draw(c);
        const ui::Rect f = frame();
        if (selected_) c.round({f.x + 6, f.bottom() - 3, f.w - 12, 3}, 1.5f, Paint::accent);
    }

private:
    bool selected_;
};

Node* row_box(Node& parent, const std::string& id = {}) {
    auto* r = id.empty() ? parent.emplace<Node>() : parent.emplace<Node>(id);
    r->axis = ui::Axis::row;
    r->gap = 8;
    return r;
}

std::u16string joined(const json& list) {
    std::u16string out;
    if (list.is_array())
        for (const auto& g : list)
            if (g.is_string()) out += (out.empty() ? u"" : u", ") + u16(g.get<std::string>());
    return out;
}

// The last part of a path, for Manage imports (the full path is the second line).
bool import_preview(const json& summary) {
    const std::string op = jstr(summary, "operation");
    return op == "import" || op == "update";
}

// Analysis that has not produced its findings: nothing is claimed about the facts of the import.
bool analysis_pending(const json& analysis) { return !analysis.is_object() || jbool(analysis, "pending"); }

std::u16string leaf(const std::string& path) {
    std::string p = path;
    while (!p.empty() && (p.back() == '\\' || p.back() == '/')) p.pop_back();
    const auto cut = p.find_last_of("\\/");
    return u16(cut == std::string::npos ? p : p.substr(cut + 1));
}

// One row of the list (D4): the title, then a muted line with the date, the size and badges. Click or Enter opens it;
// the open item's row is selected.
class Row : public ui::Box {
public:
    Row(ui::Ui& ui, std::string id, std::u16string accessible, bool selected, std::function<void()> open)
        : Box(std::move(id)), ui_(ui), selected_(selected), open_(std::move(open)) {
        role = ui::Role::list_item;
        focusable = static_cast<bool>(open_);
        name = std::move(accessible);
        padding = ui::Insets::xy(12, 8);
        gap = 2;
    }
    bool can_invoke() const override { return static_cast<bool>(open_); }
    void invoke() override {
        // Opening rebuilds the list, which destroys this row: run a copy.
        if (auto open = open_) open();
    }
    int selected_state() const override { return open_ ? (selected_ ? 1 : 0) : -1; }
    void select() override { invoke(); }
    int cursor() const override { return open_ ? 1 : 0; }
    void draw(ui::Canvas& c) override {
        const ui::Rect f = frame();
        if (selected_) c.round(f.inset(1), 4, Paint::selection, Paint::none, ui_.theme.high_contrast ? 1.f : 0.6f);
        else if (pressed_ && open_) c.round(f.inset(1), 4, Paint::text, Paint::none, 0.08f);
        else if (hovered_ && open_) c.round(f.inset(1), 4, Paint::text, Paint::none, 0.04f);
        if (selected_ && !ui_.theme.high_contrast) c.round({f.x + 1, f.y + 10, 3, f.h - 20}, 1.5f, Paint::accent);
        if (!selected_) c.round({f.x + 8, f.bottom() - 1, f.w - 16, 1}, 0, Paint::border);
    }

private:
    ui::Ui& ui_;
    bool selected_;
    std::function<void()> open_;
};

}  // namespace

// The two panes (D1): the list at its width, the splitter and the reader; below 900 DIPs only one of them, the reader
// while something is open in it, with Back.
class KnowledgeView::Split : public Node {
public:
    explicit Split(KnowledgeView& view) : Node("knowledge-split"), view_(view) {
        axis = ui::Axis::row;
        height = Sizing::fill;
    }
    bool narrow() const { return narrow_; }
    ui::Splitter* splitter = nullptr;

    bool arrange_children(ui::Tree& tree, const ui::Rect& in) override {
        narrow_ = in.w < kSinglePaneBelow;
        const bool open = view_.reader_mode_ != Reader::empty;
        Node* list = view_.list_pane_;
        Node* reader = view_.reader_;
        const bool list_shown = !narrow_ || !open;
        if (!list_shown && list->visible) view_.list_scroll_ = view_.list_->scroll_y();  // covered by the reader: Back returns here
        list->visible = list_shown;
        reader->visible = !narrow_ || open;
        splitter->visible = !narrow_;
        if (view_.back_) view_.back_->visible = narrow_ || !view_.history_.empty();
        if (narrow_) {
            tree.place(list->visible ? *list : *reader, in);
            return true;
        }
        const float lw = std::clamp(list->fixed_w, kListMin, std::max(kListMin, std::min(kListMax, in.w - 320.f)));
        const float sw = splitter->fixed_w;
        tree.place(*list, {in.x, in.y, lw, in.h});
        tree.place(*splitter, {in.x + lw, in.y, sw, in.h});
        tree.place(*reader, {in.x + lw + sw, in.y, std::max(0.f, in.w - lw - sw), in.h});
        return true;
    }

private:
    KnowledgeView& view_;
    bool narrow_ = false;
};

KnowledgeView::KnowledgeView(Shell& shell) : Node("knowledge-view"), shell_(shell) {
    height = Sizing::fill;
    gap = 12;
    ui::Ui& u = shell_.ui();
    emplace<ui::Label>(u, shell_.t("knowledge.caption"), TextStyle::caption, Paint::text_secondary, true, "knowledge-body");

    // Header (D2): the search field and the Add menu.
    auto* bar = row_box(*this, "knowledge-bar");
    ui::TextField::Options o;
    o.placeholder = shell_.t("knowledge.search");
    search_ = bar->emplace<ui::TextField>(u, "knowledge-search", shell_.t("knowledge.search"), o);
    search_->width = Sizing::fill;
    search_->on_change = [this] { query_ = search_->text(); };
    search_->on_key_down = [this](const ui::KeyEvent& e) {
        if (e.key == ui::kKeyEnter) {
            search();
            return true;
        }
        if (e.key == ui::kKeyEscape && results_.is_object()) {
            clear_search();
            return true;
        }
        return false;
    };
    auto* go = bar->emplace<ui::IconButton>(u, "knowledge-search-go", ui::icon::search, shell_.t("knowledge.search_go"));
    go->on_click = [this] { search(); };
    add_ = bar->emplace<ui::Button>(u, "knowledge-add", shell_.t("knowledge.add"), ui::Button::Kind::primary, ui::icon::add);
    add_->width = Sizing::fit;
    add_->help = shell_.t("knowledge.add_menu");
    add_->on_click = [this] { show_add_menu(); };

    // Sections (task 10.1): Sources with their tabs, Knowledge, Review and Sharing.
    sections_ = row_box(*this, "knowledge-sections");
    sections_->role = ui::Role::list;
    sections_->name = shell_.t("knowledge.sections");
    sections_->gap = 4;

    messages_ = emplace<Node>("knowledge-messages");
    messages_->gap = 4;

    // Source tabs with counts (D3).
    tabs_ = row_box(*this, "knowledge-tabs");
    tabs_->role = ui::Role::list;
    tabs_->name = shell_.t("knowledge.tabs");
    tabs_->gap = 4;

    // The list pane and the reader (D1).
    split_ = static_cast<Split*>(add(std::make_unique<Split>(*this)));
    list_pane_ = split_->emplace<Node>("knowledge-list-pane");
    list_pane_->role = ui::Role::pane;
    list_pane_->name = shell_.t("knowledge.list");
    list_pane_->width = Sizing::fixed;
    list_pane_->fixed_w = std::clamp(shell_.knowledge_list_width(), kListMin, kListMax);
    list_pane_->height = Sizing::fill;
    list_pane_->gap = 6;
    list_head_ = list_pane_->emplace<Node>("knowledge-list-head");
    list_head_->gap = 6;
    list_ = list_pane_->emplace<ui::ScrollView>("knowledge-items");
    list_->scrolls = true;
    list_->height = Sizing::fill;
    list_->role = ui::Role::list;
    split_->splitter = split_->emplace<ui::Splitter>("knowledge-splitter", shell_.t("knowledge.list_width"), *list_pane_, kListMin, kListMax);
    split_->splitter->on_resized = [this](float w) { shell_.set_knowledge_list_width(w); };
    reader_ = split_->emplace<ui::ScrollView>("knowledge-reader");
    reader_->scrolls = true;
    reader_->height = Sizing::fill;
    reader_->role = ui::Role::pane;
    reader_->name = shell_.t("knowledge.reader");
    reader_->padding = ui::Insets::xy(20, 4);
    reader_->gap = 10;

    section_ = shell_.knowledge_section();
    rebuild();
    changed();
    // Save as note from a Chat (add-save-as-note D3): the Chats view handed over a draft.
    if (const json d = shell_.take_knowledge_draft(); d.is_object()) open_draft(d);
}

void KnowledgeView::changed() {
    load_list();
    load_sharing();
    std::weak_ptr<int> alive = alive_;
    shell_.call(methods::knowledge_save_as_note, json::object(), [this, alive](Result<json> r) {
        if (!alive.lock()) return;
        const bool on = r && jbool(*r, "enabled");
        if (on == save_as_note_) return;
        save_as_note_ = on;
        rebuild();
    });
    // An open import preview learns that its analysis finished, or why it waits.
    if (preview_ && preview_dialog_ && import_preview(preview_->summary) && analysis_pending(preview_->analysis)) load_preview_analysis(false);
    if (section_ != "sources") load_section();
    if (reader_mode_ == Reader::item && item_.is_object()) open_item(jint(item_, "id"), selected_);
    else if (reader_mode_ == Reader::fact) open_fact(detail_id_);
    else if (reader_mode_ == Reader::entity) open_entity(detail_id_);
    else if (reader_mode_ == Reader::review) open_review(detail_id_);
    else if (reader_mode_ == Reader::change) open_change(detail_id_);
}

ui::Label* KnowledgeView::text(Node& parent, const std::u16string& s, Paint color, const std::string& id) {
    return add_text(parent, shell_.ui(), s, color, id);
}

ui::Button* KnowledgeView::button(Node& parent, const std::string& id, const std::u16string& label, std::function<void()> f,
                                  ui::Button::Kind kind, char16_t glyph) {
    auto* b = add_button(parent, shell_.ui(), id, label, std::move(f), kind, glyph);
    b->enabled = !actions_.busy();
    return b;
}

std::u16string KnowledgeView::size_text(long long n) {
    return format_bytes(static_cast<double>(n), shell_.ui().strings, shell_.decimal());
}

// ---- data ----------------------------------------------------------------------------------------------------------

void KnowledgeView::act(contract::Method method, const json& params, std::function<void(const json&)> done,
                        std::function<bool()> current) {
    actions_.run({}, method, params, std::move(done), std::move(current));
}

void KnowledgeView::load_list() {
    std::weak_ptr<int> alive = alive_;
    const std::string tab = tab_;
    const size_t list_request = ++list_request_;
    shell_.call(methods::knowledge_browse, {{"source", tab}, {"limit", 200}}, [this, alive, tab, list_request](Result<json> r) {
        if (!alive.lock() || tab != tab_ || list_request != list_request_) return;
        items_ = r ? (*r)["items"] : json::array();
        if (r && r->contains("counts")) counts_ = (*r)["counts"];
        if (!r) error_ = u16(r.error().message);
        rebuild();
    });
    {
        const size_t request = ++file_status_request_;
        shell_.call(methods::knowledge_status, json::object(), [this, alive, request](Result<json> r) {
            if (!alive.lock() || request != file_status_request_) return;
            folders_ = r ? json{{"folders", (*r)["folders"]}, {"documents", (*r)["documents"]}} : json(nullptr);
            file_source_error_ = r ? u"" : u16(r.error().message);
            if (r) {
                if (const json* sources = jarr(*r, "sources"))
                    for (const auto& source : *sources)
                        if (jstr(source, "kind") == "files") file_source_error_ = u16(jstr(source, "error"));
            }
            rebuild();
        });
    }
}

void KnowledgeView::load_sharing() {
    std::weak_ptr<int> alive = alive_;
    const size_t request = ++sharing_request_;
    shell_.call(methods::knowledge_sharing, json::object(), [this, alive, request](Result<json> r) {
        if (!alive.lock() || request != sharing_request_) return;
        if (r) sharing_ = *r;
        rebuild();
    });
    shell_.call(methods::knowledge_publications, json::object(), [this, alive, request](Result<json> r) {
        if (!alive.lock() || request != sharing_request_) return;
        if (r) publications_ = *r;
        rebuild();
    });
}

void KnowledgeView::withdraw_publication(const std::string& id, const std::u16string& title) {
    act(methods::knowledge_publication_withdraw, {{"publication_id", id}}, [this, title](const json& r) {
        notice_ = shell_.t(jbool(r, "pending") ? "knowledge.publication.withdraw_pending" : "knowledge.publication.withdraw_done", {{"title", title}});
        shell_.announce(notice_);
        load_sharing();
    });
}

void KnowledgeView::open_item(long long id, const std::string& key) {
    if (!id) return;
    if (reader_mode_ != Reader::item || jint(item_, "id") != id) {
        details_open_ = true;
        item_ = nullptr;
    }
    reader_mode_ = Reader::item;
    selected_ = key;
    load_item_changes(id);
    const size_t request = ++item_request_;
    std::weak_ptr<int> alive = alive_;
    shell_.call(methods::knowledge_item, {{"id", id}}, [this, alive, id, request](Result<json> r) {
        if (!alive.lock() || reader_mode_ != Reader::item || request != item_request_) return;
        if (r) {
            item_ = *r;
        } else if (jint(item_, "id") == id || item_.is_null()) {
            item_ = nullptr;
            error_ = u16(r.error().message);
            reader_mode_ = Reader::empty;
            selected_.clear();
        }
        rebuild();
    });
    rebuild();
}

// After an action on an item: shown again only while it is still the open item.
void KnowledgeView::refresh_item(long long id) {
    if (reader_mode_ == Reader::item && item_changes_of_ == id) open_item(id, selected_);
}

void KnowledgeView::open_note(long long note_id) {
    note_id_ = note_id;
    note_origin_ = nullptr;
    reader_mode_ = Reader::editor;
    selected_ = note_id ? "n" + std::to_string(note_id) : std::string();
    note_title_.clear();
    note_text_.clear();
    if (!note_id) {
        rebuild();
        return;
    }
    std::weak_ptr<int> alive = alive_;
    shell_.call(methods::knowledge_note_get, {{"id", note_id}}, [this, alive, note_id](Result<json> r) {
        if (!alive.lock() || note_id_ != note_id || reader_mode_ != Reader::editor) return;
        if (r) {
            note_title_ = u16(jstr(*r, "title"));
            note_text_ = u16(jstr(*r, "text"));
        } else {
            error_ = u16(r.error().message);
        }
        rebuild();
    });
    rebuild();
}

void KnowledgeView::open_draft(const json& draft) {
    note_id_ = 0;
    note_origin_ = draft.value("origin", json(nullptr));
    reader_mode_ = Reader::editor;
    selected_.clear();
    note_title_ = u16(jstr(draft, "title"));
    note_text_ = u16(jstr(draft, "text"));
    notice_.clear();
    rebuild();
    if (ui::Tree* t = Node::tree()) {
        std::function<Node*(Node&)> find = [&](Node& n) -> Node* {
            if (n.automation_id() == "knowledge-note-title") return &n;
            for (const auto& c : n.children())
                if (Node* f = find(*c)) return f;
            return nullptr;
        };
        if (Node* f = find(*reader_)) t->set_focus(f);
    }
    shell_.announce(shell_.t("knowledge.draft_hint"));
}

void KnowledgeView::save_mail_as_note(long long item_id) {
    act(methods::knowledge_note_draft_from_mail, {{"item_id", item_id}}, [this](const json& d) { open_draft(d); });
}

void KnowledgeView::open_origin(const json& origin) {
    if (jstr(origin, "kind") == "chat") {
        shell_.navigate(chat_hash(jstr(origin, "ref")));
        return;
    }
    const long long id = jint(origin, "item_id");
    if (!id) return;
    ++search_request_;
    results_ = nullptr;
    shown_query_.clear();
    shell_.set_knowledge_section("sources");
    section_ = "sources";
    if (tab_ != "mail") {
        tab_ = "mail";
        items_ = nullptr;
        load_list();
    }
    open_item(id, std::to_string(id));
}

void KnowledgeView::close_reader() {
    if (!history_.empty()) {
        // Back to the reader this one was opened from; the keyboard stays on Back while there is more to go back to.
        const Place p = std::move(history_.back());
        history_.pop_back();
        restore(p);
        if (!split_->narrow() && history_.empty()) focus("knowledge-reader");
        return;
    }
    // The row that is open, in any section's list: the keyboard returns to it.
    std::string open_row;
    for (const auto& c : list_->children())
        if (c->selected_state() == 1) open_row = c->automation_id();
    reader_mode_ = Reader::empty;
    item_ = nullptr;
    detail_ = nullptr;
    cited_ = nullptr;
    rebuild();
    // Back on a narrow window: the list keeps its position (it stays built while hidden) and the row its focus.
    if (ui::Tree* t = Node::tree()) {
        Node* row = nullptr;

        for (const auto& c : list_->children())
            if (!open_row.empty() && c->automation_id() == open_row) row = c.get();
        if (row) t->set_focus(row);
        else t->set_focus(search_);
        // The row was in view where the list was: the list returns there (after focusing, which may scroll).
        if (split_->narrow()) {
            list_pane_->visible = true;  // the split shows it from the next arrange; measured as shown now
            t->layout(t->viewport());
            t->scroll_to(*list_, list_scroll_);
        }
    }
}

void KnowledgeView::search() {
    if (ui::blank16(query_)) {
        clear_search();
        return;
    }
    if (actions_.busy()) return;
    const std::u16string q = query_;
    const size_t request = ++search_request_;
    act(methods::knowledge_search, {{"query", ui::to_utf8(q)}, {"limit", 20}}, [this, q](const json& r) {
        results_ = r;
        shown_query_ = q;
    }, [this, request] { return request == search_request_; });
}

void KnowledgeView::clear_search() {
    ++search_request_;
    results_ = nullptr;
    shown_query_.clear();
    query_.clear();
    search_->set_text(u"");
    rebuild();
}

void KnowledgeView::show_add_menu() {
    auto m = std::make_unique<ui::Menu>("knowledge-add-menu", shell_.t("knowledge.add_menu"));
    m->add_item(shell_.ui(), "knowledge-import-files", shell_.t("knowledge.import_files"), [this] { import_files(); });
    m->add_item(shell_.ui(), "knowledge-import-folder", shell_.t("knowledge.import_folder"), [this] { import_folder(); }, ui::icon::folder);
    m->add_item(shell_.ui(), "knowledge-new-note", shell_.t("knowledge.new_note"), [this] { open_note(0); }, ui::icon::add);
    shell_.window().overlay().show(std::move(m), add_->frame(), true);
}

void KnowledgeView::show_more_menu() {
    if (!more_ || !item_.is_object()) return;
    const long long id = jint(item_, "id");
    const std::string source = jstr(item_, "source");
    const std::string ext = jstr(item_, "ext_id");
    const std::u16string title = u16(jstr(item_, "title"));
    std::u16string impact = shell_.t("knowledge.impact_incomplete");
    if (const auto* facts = jarr(item_, "facts"))
        impact = shell_.t("knowledge.impact_listed", {{"count", u16(std::to_string(facts->size()))}});
    auto m = std::make_unique<ui::Menu>("knowledge-more-menu", shell_.t("knowledge.more"));
    // Excluding or forgetting an indexed item is previewed by the host first; a note is the user's own text and asks plainly.
    m->add_item(shell_.ui(), "knowledge-item-exclude", shell_.t("knowledge.exclude") + u"…", [this, source, ext, title] {
        Preview p;
        p.id = "knowledge-exclude";
        p.method = methods::knowledge_preview_exclusion;
        p.params = {{"kind", "item"}, {"value", source + ":" + ext}};
        p.name = title;
        start_preview(std::move(p));
    });
    m->add_item(shell_.ui(), "knowledge-item-forget", shell_.t("knowledge.forget") + u"…", [this, id, title, source, impact] {
        if (source != "notes") {
            Preview p;
            p.id = "knowledge-forget";
            p.method = methods::knowledge_preview_forget;
            p.params = {{"id", id}};
            p.name = title;
            start_preview(std::move(p));
            return;
        }
        const auto body = shell_.t("knowledge.delete_note_body", {{"name", title}}) + u"\n\n" + impact;
        ask_confirm("knowledge-forget", shell_.t("knowledge.forget_title"), body,
                    shell_.t("knowledge.forget"), [this, id] {
                        act(methods::knowledge_item_forget, {{"item_id", id}}, [this](const json&) {
                            reader_mode_ = Reader::empty;
                            item_ = nullptr;
                            selected_.clear();
                            load_list();
                        });
                    });
    }, ui::icon::del);
    shell_.window().overlay().show(std::move(m), more_->frame(), true);
}

void KnowledgeView::import_files() {
    std::vector<std::string> paths;
    for (const auto& p : shell_.pick_files()) paths.push_back(narrow(p));
    if (paths.empty()) return;
    // Each document is previewed and confirmed on its own, in the order picked.
    Preview p;
    p.id = "knowledge-import";
    p.method = methods::knowledge_preview_import;
    p.params = {{"path", paths.front()}};
    p.name = leaf(paths.front());
    p.count = paths.size();
    p.queue.assign(paths.begin() + 1, paths.end());
    start_preview(std::move(p));
}

void KnowledgeView::import_folder() {
    const std::wstring folder = shell_.pick_folder();
    if (folder.empty()) return;
    act(methods::knowledge_folder_add, {{"path", narrow(folder)}}, [this](const json&) {
        notice_ = shell_.t("knowledge.folder_added");
        shell_.announce(notice_);
        tab_ = "files";
        load_list();
    });
}

void KnowledgeView::save_note() {
    if (ui::blank16(note_title_) && ui::blank16(note_text_)) return;
    json params = {{"id", note_id_}, {"title", ui::to_utf8(note_title_)}, {"text", ui::to_utf8(note_text_)}};
    if (!note_id_ && note_origin_.is_object()) params["origin"] = note_origin_;
    act(methods::knowledge_note_save, params, [this](const json& r) {
        note_id_ = jint(r, "id");
        note_origin_ = nullptr;
        reader_mode_ = Reader::empty;
        selected_ = "n" + std::to_string(note_id_);
        notice_ = shell_.t("knowledge.note_saved");
        shell_.announce(notice_);
        tab_ = "notes";
        load_list();
    });
}

// ---- dialogs -------------------------------------------------------------------------------------------------------

void KnowledgeView::ask_confirm(const std::string& id, const std::u16string& title, const std::u16string& body,
                                const std::u16string& action, std::function<void()> confirmed) {
    auto d = std::make_unique<ui::Dialog>(shell_.ui(), id, title);
    d->body().emplace<ui::Label>(shell_.ui(), body, TextStyle::body, Paint::text, true, id + "-body");
    ui::Dialog* dp = d.get();
    d->add_button(id + "-cancel", shell_.t("knowledge.cancel"), ui::Button::Kind::standard, [dp] { dp->close(); });
    d->add_button(id + "-ok", action, ui::Button::Kind::primary, [dp, confirmed = std::move(confirmed)] {
        dp->close();
        confirmed();
    });
    shell_.window().modal().show(std::move(d));
    shell_.window().render();
}

// Sharing asks first (Sharing Knowledge Items): the title, the size and a choice of the Groups policy permits.
void KnowledgeView::ask_share(const std::string& id, const std::u16string& title, const std::u16string& size,
                              std::function<void(const std::vector<std::string>&)> share, const std::u16string& copied) {
    std::vector<std::string> groups;
    if (sharing_.is_object())
        for (const auto& g : sharing_.value("permitted_groups", json::array()))
            if (g.is_string()) groups.push_back(g.get<std::string>());
    auto d = std::make_unique<ui::Dialog>(shell_.ui(), id, shell_.t("knowledge.share_title"));
    d->body().emplace<ui::Label>(shell_.ui(), shell_.t("knowledge.share_body", {{"title", title}, {"size", size}}), TextStyle::body,
                                 Paint::text, true, id + "-body");
    if (!copied.empty()) d->body().emplace<ui::Label>(shell_.ui(), copied, TextStyle::body, Paint::warning, true, id + "-copied");
    auto checks = std::make_shared<std::vector<std::pair<std::string, ui::Checkbox*>>>();
    for (const auto& g : groups)
        checks->emplace_back(g, d->body().emplace<ui::Checkbox>(shell_.ui(), id + "-group-" + g, u16(g), groups.size() == 1));
    if (groups.empty())
        d->body().emplace<ui::Label>(shell_.ui(), shell_.t("knowledge.share_none"), TextStyle::body, Paint::text_secondary, true, id + "-none");
    ui::Dialog* dp = d.get();
    d->add_button(id + "-cancel", shell_.t("knowledge.cancel"), ui::Button::Kind::standard, [dp] { dp->close(); });
    d->add_button(id + "-confirm", shell_.t("knowledge.share_confirm"), ui::Button::Kind::primary, [dp, checks, share = std::move(share)] {
        std::vector<std::string> chosen;
        for (const auto& [g, c] : *checks)
            if (c->checked()) chosen.push_back(g);
        if (chosen.empty()) return;
        dp->close();
        share(chosen);
    });
    shell_.window().modal().show(std::move(d));
    shell_.window().render();
}

// ---- the impact preview (task 10.5) ---------------------------------------------------------------------------------

namespace {

constexpr int kPreviewFirstPage = 5, kPreviewNextPage = 20;

}  // namespace

void KnowledgeView::start_preview(Preview p) {
    auto asked = std::make_shared<Preview>(std::move(p));
    act(asked->method, asked->params, [this, asked](const json& r) {
        ++preview_request_;
        preview_ = *asked;
        preview_->summary = r;
        show_preview();
        load_preview_page("fact");
        load_preview_page("passage");
        if (import_preview(r)) load_preview_analysis(false);
    });
}

void KnowledgeView::show_preview() {
    if (!preview_) return;
    if (preview_dialog_) preview_dialog_->close();
    const std::string op = jstr(preview_->summary, "operation");
    const std::string id = preview_->id;
    auto d = std::make_unique<ui::Dialog>(shell_.ui(), id, shell_.t(op == "forget" ? "knowledge.forget_title" : op == "exclude" ? "knowledge.exclude_title" : "knowledge.preview.title." + op), 560);
    d->on_cancel = [this] { end_preview(true); };
    d->add_button(id + "-cancel", shell_.t("knowledge.cancel"), ui::Button::Kind::standard, [this] { end_preview(true); });
    d->add_button(id + "-ok", shell_.t(op == "forget" ? "knowledge.forget" : op == "exclude" ? "knowledge.exclude" : "knowledge.preview.action." + op), ui::Button::Kind::primary, [this] { confirm_preview(); });
    preview_dialog_ = shell_.window().modal().show(std::move(d));
    fill_preview();
}

// The dialog's body, built again when a page or the analysis arrives; the keyboard stays on the control it was on.
void KnowledgeView::fill_preview() {
    if (!preview_ || !preview_dialog_) return;
    Preview& p = *preview_;
    ui::Ui& u = shell_.ui();
    Node& body = preview_dialog_->body();
    ui::Tree* tree = preview_dialog_->tree();
    std::string focused;
    if (tree)
        for (const Node* n = tree->focused(); n; n = n->parent())
            if (n == &body) focused = tree->focused()->automation_id();
    body.clear_children();
    const std::string& id = p.id;
    const std::string op = jstr(p.summary, "operation");
    const auto n16 = [](long long n) { return u16(std::to_string(n)); };
    const auto count = [&](const char* group, const char* key) {
        const json* g = jobj(p.summary, group);
        return g ? jint(*g, key) : 0;
    };
    std::u16string intro = shell_.t(op == "forget" ? "knowledge.forget_body" : op == "exclude" ? "knowledge.exclude_body" : "knowledge.preview.body." + op, {{"name", p.name}});
    if (p.count > 1) intro += u" " + shell_.t("knowledge.preview.queue", {{"i", n16(static_cast<long long>(p.position))}, {"n", n16(static_cast<long long>(p.count))}});
    body.emplace<ui::Label>(u, intro, TextStyle::body, Paint::text, true, id + "-body");
    if (p.stale) body.emplace<ui::Label>(u, shell_.t("knowledge.preview.stale"), TextStyle::body, Paint::warning, true, id + "-stale");
    body.emplace<ui::Label>(u, shell_.t("knowledge.preview.passages", {{"added", n16(count("passages", "added"))},
                                                                         {"kept", n16(count("passages", "kept"))},
                                                                         {"again", n16(count("passages", "redated") + count("passages", "rechecked"))},
                                                                         {"removed", n16(count("passages", "removed"))}}),
                            TextStyle::body, Paint::text, true, id + "-passages");
    body.emplace<ui::Label>(u, count("facts", "affected") ? shell_.t("knowledge.preview.facts", {{"unsupported", n16(count("facts", "unsupported"))},
                                                                                                  {"weakened", n16(count("facts", "weakened"))}})
                                                          : shell_.t("knowledge.preview.facts_none"),
                            TextStyle::body, Paint::text, true, id + "-facts");
    if (count("shares", "affected"))
        body.emplace<ui::Label>(u, shell_.t("knowledge.preview.shares", {{"n", n16(count("shares", "affected"))}}), TextStyle::body, Paint::warning, true,
                                id + "-shares");

    // The effects one by one, in pages, in a list of bounded height.
    auto* list = body.emplace<ui::ScrollView>(id + "-effects");
    list->height = ui::Sizing::fixed;
    list->fixed_h = 220;
    list->gap = 6;
    const auto fact_text = [&](const json& described) {
        const json* f = jobj(described, "fact");
        return f ? u16(jstr(*f, "text")) : shell_.t("knowledge.preview.fact_withheld");
    };
    const auto line = [&](const std::u16string& s, const std::string& line_id, Paint paint = Paint::text) {
        list->emplace<ui::Label>(u, s, TextStyle::caption, paint, true, line_id);
    };
    const auto more = [&](const std::string& what, size_t have, long long total, std::function<void()> load) {
        if (static_cast<long long>(have) >= total) return;
        button(*list, id + "-more-" + what, shell_.t("knowledge.preview.more_" + what, {{"n", n16(total - static_cast<long long>(have))}}),
               std::move(load), ui::Button::Kind::subtle);
    };
    size_t i = 0;
    for (const auto& f : p.facts)
        line(shell_.t("knowledge.preview.fact." + jstr(f, "effect"), {{"fact", fact_text(f)},
                                                                      {"before", n16(jint(f, "supports_before"))},
                                                                      {"after", n16(jint(f, "supports_after"))}}),
             id + "-fact-" + std::to_string(i++));
    more("facts", p.facts.size(), p.facts_total, [this] { load_preview_page("fact"); });
    i = 0;
    for (const auto& e : p.passages)
        line(shell_.t("knowledge.preview.passage." + jstr(e, "effect")) + u": " + u16(jstr(e, "text")), id + "-passage-" + std::to_string(i++),
             Paint::text_secondary);
    more("passages", p.passages.size(), p.passages_total, [this] { load_preview_page("passage"); });

    // What the import says, once analyzed; otherwise that it is not known yet, and why.
    bool analyzed = false;
    if (import_preview(p.summary)) {
        std::string state = p.analysis.is_object() ? jstr(p.analysis, "state") : "analyzing";
        if (state != "done" && state != "waiting" && state != "failed" && state != "off" && state != "too_large") state = "analyzing";
        analyzed = state == "done";
        if (analyzed) {
            const json counts = p.analysis.value("counts", json::object());
            body.emplace<ui::Label>(u, shell_.t("knowledge.preview.analysis.done", {{"add", n16(jint(counts, "add"))},
                                                                                    {"corroborate", n16(jint(counts, "corroborate"))},
                                                                                    {"dispute", n16(jint(counts, "dispute"))}}),
                                    TextStyle::body, Paint::text, true, id + "-analysis");
            i = 0;
            for (const auto& e : p.findings) {
                const std::string effect = jstr(e, "effect");
                std::u16string s = shell_.t("knowledge.preview.finding." + effect, {{"fact", u16(jstr(e, "text"))}});
                if (effect == "dispute") {
                    const json* existing = jobj(e, "existing");
                    s += u" ↔ " + (existing ? fact_text(*existing) : u16(jstr(e, "other_text")));
                    if (!jstr(e, "evidence").empty()) s += u" · “" + u16(jstr(e, "evidence")) + u"” / “" + u16(jstr(e, "existing_evidence")) + u"”";
                }
                line(s, id + "-finding-" + std::to_string(i++), effect == "dispute" ? Paint::warning : Paint::text);
            }
            more("findings", p.findings.size(), p.findings_total, [this] { load_preview_analysis(true); });
        } else {
            body.emplace<ui::Label>(u, shell_.t("knowledge.preview.analysis." + state, {{"reason", u16(jstr(p.analysis, "reason"))}}), TextStyle::body,
                                    Paint::warning, true, id + "-analysis");
        }
    }
    // Never complete: the stages this preview leaves out are named, and accepted explicitly.
    std::u16string stages;
    const bool all_analyzed = analyzed && !count("passages", "redated") && !count("passages", "rechecked");
    for (const auto& s : p.summary.value("pending", json::array())) {
        const std::string stage = jstr(s, "stage");
        if (all_analyzed && (stage == "extraction" || stage == "consistency")) continue;
        stages += (stages.empty() ? u"" : u", ") + shell_.t("knowledge.preview.stage." + stage);
    }
    if (!stages.empty())
        body.emplace<ui::Label>(u, shell_.t("knowledge.preview.pending", {{"stages", stages}}), TextStyle::body, Paint::text_secondary, true, id + "-pending");
    auto* accept = body.emplace<ui::Checkbox>(u, id + "-accept", shell_.t("knowledge.preview.accept"), p.accepted);
    accept->on_change = [this](bool on) {
        if (preview_) preview_->accepted = on;
    };
    if (!p.problem.empty()) body.emplace<ui::Label>(u, p.problem, TextStyle::caption, Paint::error, true, id + "-problem");
    body.relayout();
    if (tree && !focused.empty()) {
        std::function<Node*(Node&)> find = [&](Node& n) -> Node* {
            if (n.automation_id() == focused) return &n;
            for (const auto& c : n.children())
                if (Node* f = find(*c)) return f;
            return nullptr;
        };
        Node* again = find(body);
        tree->layout_if_needed();
        tree->set_focus(again ? again : accept);
    }
    shell_.window().render();
}

void KnowledgeView::load_preview_page(const std::string& kind) {
    if (!preview_) return;
    const bool fact = kind == "fact";
    const size_t have = (fact ? preview_->facts : preview_->passages).size();
    const size_t request = preview_request_;
    std::weak_ptr<int> alive = alive_;
    shell_.call(methods::knowledge_preview_page,
                {{"token", jstr(preview_->summary, "token")}, {"kind", kind}, {"offset", have}, {"limit", have ? kPreviewNextPage : kPreviewFirstPage}},
                [this, alive, request, fact, have](Result<json> r) {
                    if (!alive.lock() || request != preview_request_ || !preview_ || !r) return;
                    json& entries = fact ? preview_->facts : preview_->passages;
                    if (entries.size() != have) return;  // asked twice
                    for (const auto& e : r->value("entries", json::array())) entries.push_back(e);
                    (fact ? preview_->facts_total : preview_->passages_total) = jint(*r, "total");
                    fill_preview();
                });
}

void KnowledgeView::load_preview_analysis(bool more) {
    if (!preview_) return;
    const size_t have = more ? preview_->findings.size() : 0;
    const size_t request = preview_request_;
    std::weak_ptr<int> alive = alive_;
    shell_.call(methods::knowledge_preview_analysis, {{"token", jstr(preview_->summary, "token")}, {"offset", have}, {"limit", have ? kPreviewNextPage : kPreviewFirstPage}},
                [this, alive, request, have](Result<json> r) {
                    if (!alive.lock() || request != preview_request_ || !preview_ || !r) return;
                    if (have && preview_->findings.size() != have) return;
                    if (!have) preview_->findings = json::array();
                    for (const auto& e : r->value("entries", json::array())) preview_->findings.push_back(e);
                    preview_->findings_total = jint(*r, "total");
                    preview_->analysis = *r;
                    preview_->analysis.erase("entries");
                    fill_preview();
                });
}

void KnowledgeView::confirm_preview() {
    if (!preview_ || preview_->confirming) return;
    if (!preview_->accepted) {
        preview_->problem = shell_.t("knowledge.preview.accept_missing");
        shell_.announce(preview_->problem);
        fill_preview();
        return;
    }
    preview_->confirming = true;
    const size_t request = preview_request_;
    std::weak_ptr<int> alive = alive_;
    shell_.call(methods::knowledge_preview_confirm, {{"token", jstr(preview_->summary, "token")}, {"accept_incomplete", true}},
                [this, alive, request](Result<json> r) {
                    if (!alive.lock() || request != preview_request_ || !preview_) return;
                    Preview done = *preview_;
                    if (!r && r.error().code == "stale") {
                        // What was reviewed no longer holds: the change is previewed again and must be confirmed again.
                        end_preview(false);
                        Preview again;
                        again.id = done.id;
                        again.method = done.method;
                        again.params = done.params;
                        again.name = done.name;
                        again.queue = done.queue;
                        again.position = done.position;
                        again.count = done.count;
                        again.stale = true;
                        shell_.announce(shell_.t("knowledge.preview.stale"));
                        start_preview(std::move(again));
                        return;
                    }
                    if (!r) {
                        preview_->confirming = false;
                        preview_->problem = u16(r.error().message);
                        shell_.announce(shell_.error_text(preview_->problem));
                        fill_preview();
                        return;
                    }
                    end_preview(false);
                    if (import_preview(done.summary)) {
                        notice_ = shell_.t("knowledge.imported");
                        shell_.announce(notice_);
                        tab_ = "files";
                        if (!done.queue.empty()) {
                            Preview next;
                            next.id = done.id;
                            next.method = done.method;
                            next.params = {{"path", done.queue.front()}};
                            next.name = leaf(done.queue.front());
                            next.queue.assign(done.queue.begin() + 1, done.queue.end());
                            next.position = done.position + 1;
                            next.count = done.count;
                            load_list();
                            start_preview(std::move(next));
                            return;
                        }
                    } else {
                        reader_mode_ = Reader::empty;
                        item_ = nullptr;
                        selected_.clear();
                    }
                    load_list();
                    rebuild();
                });
}

// Closes the dialog; a cancelled preview is deleted by the host, with its analysis.
void KnowledgeView::end_preview(bool cancel) {
    ++preview_request_;
    if (ui::Dialog* d = std::exchange(preview_dialog_, nullptr)) d->close();
    if (cancel && preview_) shell_.call(methods::knowledge_preview_cancel, {{"token", jstr(preview_->summary, "token")}});
    preview_.reset();
    shell_.window().render();
}

// ---- publishing categories (task 10.2) -----------------------------------------------------------------------------

void KnowledgeView::start_publish(long long category, const json& publication) {
    if (publish_dialog_) return;
    act(methods::knowledge_publication_options, json::object(), [this, category, publication](const json& options) {
        ++publish_request_;
        publish_ = Publish{};
        publish_->options = options;
        if (category) publish_->categories.insert(category);
        if (publication.is_object()) {
            // The next version starts from what is published: its categories, Groups and title.
            publish_->publication_id = jstr(publication, "publication_id");
            for (const auto& c : publication.value("categories", json::array()))
                if (c.is_number_integer()) publish_->categories.insert(c.get<long long>());
            for (const auto& g : publication.value("groups", json::array()))
                if (g.is_string()) publish_->groups.insert(g.get<std::string>());
            publish_->title = u16(jstr(publication, "title"));
        } else if (const json* g = jobj(options, "groups"); g && g->size() == 1) {
            // One permitted Group is chosen for the user; with several, nobody is chosen for them.
            publish_->groups.insert((*g)[0].get<std::string>());
        }
        auto d = std::make_unique<ui::Dialog>(shell_.ui(), "knowledge-publish",
                                              shell_.t(publication.is_object() ? "knowledge.publish.update_title" : "knowledge.publish.title"), 600);
        d->on_cancel = [this] { end_publish(); };
        publish_dialog_ = shell_.window().modal().show(std::move(d));
        fill_publish();
    });
}

// The dialog's body and buttons for its step: choosing, or reviewing the exact payload. The keyboard stays on the
// control it was on, by automation id, when a new preview arrives.
void KnowledgeView::fill_publish() {
    if (!publish_ || !publish_dialog_) return;
    Publish& p = *publish_;
    ui::Ui& u = shell_.ui();
    ui::Dialog& d = *publish_dialog_;
    ui::Tree* tree = d.tree();
    std::string focused;
    if (tree && tree->focused())
        for (const Node* n = tree->focused(); n; n = n->parent())
            if (n == &d) focused = tree->focused()->automation_id();
    Node& body = d.body();
    body.clear_children();
    if (Node* footer = d.children().back().get()) footer->clear_children();
    const auto label = [&](const std::u16string& s, const std::string& id, Paint paint = Paint::text, TextStyle style = TextStyle::body) {
        return body.emplace<ui::Label>(u, s, style, paint, true, id);
    };
    const std::string company = jstr(p.options, "company");
    const auto group_name = [&](const std::string& g) {
        return g == company ? shell_.t("knowledge.publish.company", {{"group", u16(g)}}) : u16(g);
    };
    if (!jbool(p.options, "available")) {
        const std::string reason = jstr(p.options, "reason", "unavailable");
        label(shell_.t("knowledge.publish.unavailable." + reason), "knowledge-publish-unavailable", Paint::warning);
        d.add_button("knowledge-publish-cancel", shell_.t("knowledge.publish.close"), ui::Button::Kind::standard, [this] { end_publish(); });
    } else if (p.preview.is_null()) {
        // Step 1: what and to whom.
        label(shell_.t("knowledge.publish.choose"), "knowledge-publish-intro");
        body.emplace<ui::Label>(u, shell_.t("knowledge.categories"), TextStyle::body_strong)->role = ui::Role::heading;
        for (const auto& c : p.options.value("categories", json::array())) {
            const long long id = jint(c, "id");
            auto* box = body.emplace<ui::Checkbox>(u, "knowledge-publish-category-" + std::to_string(id), u16(jstr(c, "name")), p.categories.count(id) > 0);
            box->on_change = [this, id](bool on) {
                if (!publish_) return;
                if (on) publish_->categories.insert(id);
                else publish_->categories.erase(id);
            };
        }
        body.emplace<ui::Label>(u, shell_.t("knowledge.publish.groups"), TextStyle::body_strong)->role = ui::Role::heading;
        const json groups = p.options.value("groups", json::array());
        if (groups.empty()) label(shell_.t("knowledge.publish.no_groups"), "knowledge-publish-no-groups", Paint::text_secondary);
        for (const auto& gj : groups) {
            const std::string g = gj.get<std::string>();
            auto* box = body.emplace<ui::Checkbox>(u, "knowledge-publish-group-" + g, group_name(g), p.groups.count(g) > 0);
            box->on_change = [this, g](bool on) {
                if (!publish_) return;
                if (on) publish_->groups.insert(g);
                else publish_->groups.erase(g);
            };
        }
        if (!company.empty())
            label(shell_.t("knowledge.publish.company_about", {{"group", u16(company)}}), "knowledge-publish-company-about", Paint::text_secondary,
                  TextStyle::caption);
        ui::TextField::Options o;
        o.placeholder = shell_.t("knowledge.publish.title_placeholder");
        auto* title = body.emplace<ui::TextField>(u, "knowledge-publish-name", shell_.t("knowledge.publish.name"), o);
        title->set_text(p.title);
        title->on_change = [this, title] {
            if (publish_) publish_->title = title->text();
        };
        if (!p.problem.empty()) label(p.problem, "knowledge-publish-problem", Paint::error, TextStyle::caption);
        d.add_button("knowledge-publish-cancel", shell_.t("knowledge.cancel"), ui::Button::Kind::standard, [this] { end_publish(); });
        d.add_button("knowledge-publish-preview", shell_.t("knowledge.publish.preview"), ui::Button::Kind::primary, [this] {
            if (!publish_) return;
            if (publish_->categories.empty() || publish_->groups.empty()) {
                publish_->problem = shell_.t("knowledge.publish.choose_missing");
                shell_.announce(publish_->problem);
                fill_publish();
                return;
            }
            publish_->exclude.clear();
            preview_publish();
        });
    } else {
        // Step 2: exactly what recipients will see, what is left out and why.
        const json& v = p.preview;
        if (p.stale) label(shell_.t("knowledge.publish.stale"), "knowledge-publish-stale", Paint::warning);
        label(shell_.t("knowledge.publish.shown_title", {{"title", u16(jstr(v, "title"))}}), "knowledge-publish-shown-title");
        std::u16string audience;
        for (const auto& g : v.value("groups", json::array())) audience += (audience.empty() ? u"" : u", ") + group_name(g.get<std::string>());
        label(shell_.t("knowledge.publish.audience", {{"groups", audience}}), "knowledge-publish-audience");
        if (v.contains("company"))
            label(shell_.t("knowledge.publish.company_about", {{"group", u16(jstr(v, "company"))}}), "knowledge-publish-company-about", Paint::warning);
        label(shell_.t("knowledge.publish.update"), "knowledge-publish-update", Paint::text_secondary);
        // The next version: what changes for recipients.
        if (v.contains("kept"))
            label(shell_.t("knowledge.publish.changes", {{"kept", u16(std::to_string(jint(v, "kept")))}, {"new", u16(std::to_string(jint(v, "new")))},
                                                         {"removed", u16(std::to_string(jint(v, "removed")))}}),
                  "knowledge-publish-changes");
        if (const json* added = jarr(v, "added_groups"); added && !added->empty()) {
            std::u16string names;
            for (const auto& g : *added) names += (names.empty() ? u"" : u", ") + group_name(g.get<std::string>());
            label(shell_.t("knowledge.publish.added_groups", {{"groups", names}}), "knowledge-publish-added-groups", Paint::warning);
        }
        for (const auto& n : v.value("notices", json::array()))
            label(shell_.t("knowledge.publish.notice." + jstr(n, "kind"), {{"n", u16(std::to_string(jint(n, "entries")))}}),
                  "knowledge-publish-notice-" + jstr(n, "kind"), Paint::warning);
        auto* list = body.emplace<ui::ScrollView>("knowledge-publish-entries");
        list->height = ui::Sizing::fixed;
        list->fixed_h = 260;
        list->gap = 6;
        list->name = shell_.t("knowledge.publish.entries", {{"n", u16(std::to_string(jint(v, "selected")))}});
        size_t i = 0;
        for (const auto& e : v.value("entries", json::array())) {
            const std::string sid = std::to_string(i++);
            const long long fact = jint(e, "fact_id");
            auto* box = list->emplace<ui::Checkbox>(u, "knowledge-publish-entry-" + sid, u16(jstr(e, "text")), jbool(e, "selected"));
            box->on_change = [this, fact](bool on) {
                if (!publish_ || publish_->busy) return;
                if (on) publish_->exclude.erase(fact);
                else publish_->exclude.insert(fact);
                preview_publish();  // the payload is always the one previewed
            };
            if (e.contains("change"))
                list->emplace<ui::Label>(u, shell_.t("knowledge.publish.change." + jstr(e, "change")), TextStyle::caption, Paint::text_secondary, true,
                                         "knowledge-publish-change-" + sid);
            size_t j = 0;
            for (const auto& x : e.value("evidence", json::array()))
                list->emplace<ui::Label>(u, u"“" + u16(jstr(x, "text")) + u"” — " + u16(jstr(x, "title")), TextStyle::caption, Paint::text_secondary, true,
                                         "knowledge-publish-evidence-" + sid + "-" + std::to_string(j++));
        }
        i = 0;
        for (const auto& x : v.value("excluded", json::array())) {
            const std::string reason = jstr(x, "reason");
            std::u16string kinds;
            for (const auto& k : x.value("kinds", json::array())) kinds += (kinds.empty() ? u"" : u", ") + shell_.t("knowledge.publish.kind." + k.get<std::string>());
            const std::u16string what = x.contains("text") ? u16(jstr(x, "text")) : shell_.t("knowledge.publish.withheld_fact");
            list->emplace<ui::Label>(u, shell_.t("knowledge.publish.excluded." + reason, {{"fact", what}, {"kinds", kinds}}), TextStyle::caption, Paint::warning,
                                     true, "knowledge-publish-excluded-" + std::to_string(i++));
        }
        if (!p.problem.empty()) label(p.problem, "knowledge-publish-problem", Paint::error, TextStyle::caption);
        d.add_button("knowledge-publish-back", shell_.t("knowledge.publish.back"), ui::Button::Kind::standard, [this] {
            if (!publish_) return;
            if (publish_->preview.contains("token")) shell_.call(methods::knowledge_publication_cancel, {{"token", jstr(publish_->preview, "token")}});
            ++publish_request_;
            publish_->preview = nullptr;
            publish_->problem.clear();
            publish_->stale = false;
            fill_publish();
        });
        d.add_button("knowledge-publish-cancel", shell_.t("knowledge.cancel"), ui::Button::Kind::standard, [this] { end_publish(); });
        d.add_button("knowledge-publish-ok", shell_.t("knowledge.publish.confirm"), ui::Button::Kind::primary, [this] { confirm_publish(); });
    }
    d.relayout();
    if (tree) {
        std::function<Node*(Node&)> find = [&](Node& n) -> Node* {
            if (!focused.empty() && n.automation_id() == focused) return &n;
            for (const auto& c : n.children())
                if (Node* f = find(*c)) return f;
            return nullptr;
        };
        tree->layout_if_needed();
        if (Node* again = find(d)) tree->set_focus(again);
        else if (Node* first = tree->next_focus(nullptr)) tree->set_focus(first);
    }
    shell_.window().render();
}

void KnowledgeView::preview_publish() {
    if (!publish_) return;
    Publish& p = *publish_;
    if (p.preview.is_object() && p.preview.contains("token")) shell_.call(methods::knowledge_publication_cancel, {{"token", jstr(p.preview, "token")}});
    json request = {{"categories", std::vector<long long>(p.categories.begin(), p.categories.end())},
                    {"groups", std::vector<std::string>(p.groups.begin(), p.groups.end())},
                    {"title", ui::to_utf8(p.title)},
                    {"exclude", std::vector<long long>(p.exclude.begin(), p.exclude.end())}};
    if (!p.publication_id.empty()) request["publication_id"] = p.publication_id;
    p.busy = true;
    const size_t request_id = ++publish_request_;
    std::weak_ptr<int> alive = alive_;
    shell_.call(methods::knowledge_publication_preview, request, [this, alive, request_id](Result<json> r) {
        if (!alive.lock() || !publish_ || request_id != publish_request_) return;
        publish_->busy = false;
        if (!r) {
            publish_->problem = u16(r.error().message);
            shell_.announce(shell_.error_text(publish_->problem));
        } else {
            publish_->problem.clear();
            publish_->preview = *r;
            if (publish_->preview.is_object() && !publish_->preview.contains("token")) publish_->problem = shell_.t("knowledge.publish.nothing");
        }
        fill_publish();
    });
}

void KnowledgeView::confirm_publish() {
    if (!publish_ || publish_->busy || !publish_->preview.is_object()) return;
    const std::string token = jstr(publish_->preview, "token");
    if (token.empty()) {
        publish_->problem = shell_.t("knowledge.publish.nothing");
        shell_.announce(publish_->problem);
        fill_publish();
        return;
    }
    publish_->busy = true;
    const size_t request_id = publish_request_;
    std::weak_ptr<int> alive = alive_;
    shell_.call(methods::knowledge_publication_confirm, {{"token", token}}, [this, alive, request_id](Result<json> r) {
        if (!alive.lock() || !publish_ || request_id != publish_request_) return;
        publish_->busy = false;
        if (!r && r.error().code == "stale") {
            // What was reviewed no longer holds: the new preview is shown and must be confirmed again.
            publish_->stale = true;
            publish_->preview = json::object();
            shell_.announce(shell_.t("knowledge.publish.stale"));
            preview_publish();
            return;
        }
        if (!r) {
            publish_->problem = u16(r.error().message);
            shell_.announce(shell_.error_text(publish_->problem));
            fill_publish();
            return;
        }
        std::u16string groups;
        for (const auto& g : r->value("groups", json::array())) groups += (groups.empty() ? u"" : u", ") + u16(g.get<std::string>());
        notice_ = shell_.t("knowledge.publish.done", {{"n", u16(std::to_string(jint(*r, "entries")))}, {"groups", groups}});
        shell_.announce(notice_);
        publish_->preview = nullptr;  // confirmed: nothing to cancel
        end_publish();
        load_sharing();
    });
}

void KnowledgeView::end_publish() {
    ++publish_request_;
    if (publish_ && publish_->preview.is_object() && publish_->preview.contains("token"))
        shell_.call(methods::knowledge_publication_cancel, {{"token", jstr(publish_->preview, "token")}});
    if (ui::Dialog* d = std::exchange(publish_dialog_, nullptr)) d->close();
    publish_.reset();
    shell_.window().render();
}

// ---- the view ------------------------------------------------------------------------------------------------------

void KnowledgeView::rebuild() {
    // The keyboard stays on the element it was on when that element is built again (a row, a tab, an action).
    std::string focused;
    ui::Tree* tree = Node::tree();
    if (tree && tree->focused())
        for (const Node* n = tree->focused(); n; n = n->parent())
            if (n == this) {
                focused = tree->focused()->automation_id();
                break;
            }
    rebuild_messages();
    rebuild_sections();
    rebuild_tabs();
    rebuild_list();
    rebuild_reader();
    if (!tree) return;
    relayout();
    invalidate();
    // Back: the reader returns to where it was once its content is shown again.
    const bool shown = reader_mode_ == Reader::item ? item_.is_object() && item_changes_of_ == jint(item_, "id") && item_changes_.is_object()
                                                    : detail_.is_object();
    if (pending_scroll_ >= 0 && shown) {
        tree->layout(tree->viewport());
        tree->scroll_to(*reader_, pending_scroll_);
        pending_scroll_ = -1;
    }
    if (!focused.empty() && tree->focused() != search_) {
        std::function<Node*(Node&)> find = [&](Node& n) -> Node* {
            if (n.automation_id() == focused && n.visible) return &n;
            for (const auto& c : n.children())
                if (Node* f = find(*c)) return f;
            return nullptr;
        };
        if (Node* n = find(*this)) tree->set_focus(n);
    }
}

void KnowledgeView::rebuild_messages() {
    messages_->clear_children();
    if (const json* items = jarr(sharing_, "items"); items &&
        std::any_of(items->begin(), items->end(), [](const json& item) { return jstr(item, "state") == "unsharing"; }))
        text(*messages_, shell_.t("knowledge.pending_withdrawal"), Paint::warning, "knowledge-pending-withdrawal");
    if (sharing_.is_object() && !jbool(sharing_, "enabled"))
        messages_->emplace<ui::Label>(shell_.ui(), shell_.t("knowledge.sharing_off"), TextStyle::caption, Paint::text_secondary, true,
                                      "knowledge-sharing-off");
    if (!file_source_error_.empty() && (tab_ == "files" || results_.is_object()))
        text(*messages_, shell_.t("knowledge.file_source_warning", {{"reason", file_source_error_}}), Paint::warning,
             "knowledge-source-warning-files");
    if (!notice_.empty()) messages_->emplace<ui::Label>(shell_.ui(), notice_, TextStyle::caption, Paint::text_secondary, true, "knowledge-notice");
    if (!error_.empty()) text(*messages_, shell_.error_text(error_), Paint::error, "knowledge-error");
    messages_->visible = !messages_->children().empty();
}

void KnowledgeView::rebuild_tabs() {
    tabs_->clear_children();
    tabs_->visible = section_ == "sources";
    for (const char* t : kTabs) {
        const std::string tab = t;
        // Teams chats (add-local-outlook-and-teams) get a tab only once that Source has items, so the row stays short.
        if (tab == "teams" && tab_ != tab && !(counts_.is_object() && jint(counts_, "teams") > 0)) continue;
        std::u16string label = shell_.t("knowledge.tab." + tab);
        if (counts_.is_object() && counts_.contains(tab))
            label = shell_.t("knowledge.tab_count", {{"name", label}, {"n", u16(std::to_string(jint(counts_, tab.c_str())))}});
        const bool on = tab == tab_ && !results_.is_object();
        auto* b = tabs_->emplace<TabButton>(shell_.ui(), "knowledge-tab-" + tab, label, on);
        b->on_click = [this, tab] {
            if (tab_ == tab && !results_.is_object()) return;
            ++search_request_;
            if (tab_ != tab) {
                tab_ = tab;
                items_ = nullptr;
                load_list();
            }
            results_ = nullptr;
            shown_query_.clear();
            rebuild();
        };
        b->name = on ? shell_.t("knowledge.tab_selected", {{"name", label}}) : label;
        b->enabled = true;
    }
}

void KnowledgeView::rebuild_list() {
    list_head_->clear_children();
    list_->clear_children();
    ui::Ui& u = shell_.ui();

    // Search results (D2): title, Source and date, and a two-line snippet; each opens its item.
    if (results_.is_object()) {
        list_->name = shell_.t("knowledge.results");
        auto* head = row_box(*list_head_, "knowledge-results-head");
        auto* h = head->emplace<ui::Label>(u, shell_.t("knowledge.results_for", {{"query", shown_query_}}), TextStyle::body_strong,
                                           Paint::text, true, "knowledge-results-title");
        h->role = ui::Role::heading;
        h->padding.top = 6;
        button(*head, "knowledge-search-clear", shell_.t("knowledge.clear_search"), [this] { clear_search(); }, ui::Button::Kind::subtle)
            ->enabled = true;
        const json& passages = results_["passages"];
        if (passages.empty()) text(*list_, shell_.t("knowledge.no_results"), Paint::text_secondary, "knowledge-no-results");
        int n = 0;
        for (const auto& p : passages) {
            const std::string source = jstr(p, "source");
            const std::u16string title = u16(jstr(p, "title"));
            const std::u16string meta = source == "team"
                                            ? shell_.t("knowledge.team_meta", {{"owner", u16(jstr(p, "owner"))}, {"groups", joined(p.value("groups", json::array()))}})
                                            : shell_.t("knowledge.result_meta", {{"source", shell_.t("knowledge.tab." + source)}, {"date", shell_.date_of(jstr(p, "date"))}});
            const std::u16string label = source == "team"
                                             ? shell_.t("knowledge.team_result", {{"title", title}, {"owner", u16(jstr(p, "owner"))},
                                                                                  {"groups", joined(p.value("groups", json::array()))}})
                                             : shell_.t("knowledge.result", {{"title", title}, {"source", shell_.t("knowledge.tab." + source)},
                                                                             {"date", shell_.date_of(jstr(p, "date"))}});
            const long long id = jint(p, "item_id");
            const std::string key = std::to_string(id);
            std::function<void()> open;
            if (id) open = [this, id, key] {
                history_.clear();
                cited_ = nullptr;
                open_item(id, key);
            };
            auto* row = list_->add(std::make_unique<Row>(u, "knowledge-result-" + std::to_string(n), label,
                                                         id && reader_mode_ == Reader::item && selected_ == key, std::move(open)));
            row->emplace<ui::Label>(u, title, TextStyle::body_strong, Paint::text, false)->role = ui::Role::none;
            row->emplace<ui::Label>(u, meta, TextStyle::caption, Paint::text_secondary, false)->role = ui::Role::none;
            // The fact the passage was extracted to, in one sentence, above the passage it comes from (add-knowledge-salience D3).
            if (const std::string statement = jstr(p, "statement"); !statement.empty())
                row->emplace<ui::Label>(u, u16(statement), TextStyle::body, Paint::text, true, "knowledge-result-statement-" + std::to_string(n))
                    ->role = ui::Role::none;
            std::string passage = jstr(p, "text");
            if (passage.size() > 220) passage = utf8_truncate(passage, 220) + "…";
            row->emplace<ui::Label>(u, u16(passage), TextStyle::caption, Paint::text_secondary, true)->role = ui::Role::none;
            ++n;
        }
        if (const std::string note = jstr(results_, "team_note"); !note.empty())
            text(*list_, shell_.t("knowledge.team_not_searched"), Paint::text_secondary, "knowledge-team-note");
        return;
    }

    if (section_ != "sources") {
        build_section_list();
        list_head_->visible = !list_head_->children().empty();
        return;
    }

    // The rows of the Source tab (D4), with Manage imports above the documents (D6).
    list_->name = shell_.t("knowledge.items");
    if (tab_ == "files") {
        auto* m = button(*list_head_, "knowledge-manage-imports", shell_.t("knowledge.manage_imports"), [this] {
            history_.clear();
            reader_mode_ = Reader::imports;
            selected_.clear();
            rebuild();
        }, ui::Button::Kind::subtle);
        m->role = ui::Role::link;
        m->enabled = true;
    }
    list_head_->visible = !list_head_->children().empty();
    if (!items_.is_array()) {
        text(*list_, shell_.t("common.loading"), Paint::text_secondary);
        return;
    }
    if (items_.empty()) {
        text(*list_, shell_.t("knowledge.no_items"), Paint::text_secondary, "knowledge-no-items");
        return;
    }
    for (const auto& it : items_) {
        const long long id = jint(it, "id"), note_id = jint(it, "note_id");
        const std::string key = note_id ? "n" + std::to_string(note_id) : std::to_string(id);
        const std::u16string title = u16(jstr(it, "title"));
        const std::u16string meta = shell_.t("knowledge.row_meta", {{"date", shell_.date_of(jstr(it, "date"))}, {"size", size_text(jint(it, "size"))}});
        std::u16string accessible = shell_.t("knowledge.row", {{"title", title}, {"date", shell_.date_of(jstr(it, "date"))}, {"size", size_text(jint(it, "size"))}});
        const json* row_share = jobj(it, "sharing");
        const bool unverified = row_share && jstr(*row_share, "state") == "unverified";
        if (jbool(it, "pending")) accessible += u" · " + shell_.t("knowledge.state_pending");
        if (jbool(it, "shared")) accessible += u" · " + shell_.t("knowledge.state_shared");
        if (unverified) accessible += u" · " + shell_.t("knowledge.state_unverified");
        auto* row = list_->add(std::make_unique<Row>(u, "knowledge-row-" + key, accessible, selected_ == key && reader_mode_ != Reader::empty,
                                                     [this, id, note_id, key] {
                                                         history_.clear();
                                                         cited_ = nullptr;
                                                         if (id) open_item(id, key);
                                                         else open_note(note_id);
                                                     }));
        row->emplace<ui::Label>(u, title, TextStyle::body, Paint::text, false)->role = ui::Role::none;
        auto* line = row_box(*row);
        line->gap = 6;
        line->emplace<ui::Label>(u, meta, TextStyle::caption, Paint::text_secondary, false)->role = ui::Role::none;
        if (jbool(it, "shared")) {
            auto* b = line->emplace<ui::Badge>(u, shell_.t("knowledge.badge_shared"), Paint::surface_alt, Paint::text_secondary);
            b->role = ui::Role::none;
            if (const json* s = jobj(it, "sharing")) b->help = shell_.t("knowledge.shared_with", {{"groups", joined(s->value("groups", json::array()))}});
        }
        if (unverified)
            line->emplace<ui::Badge>(u, shell_.t("knowledge.state_unverified"), Paint::surface_alt, Paint::warning)->role = ui::Role::none;
        if (jbool(it, "pending"))
            line->emplace<ui::Badge>(u, shell_.t("knowledge.badge_pending"), Paint::surface_alt, Paint::text_secondary)->role = ui::Role::none;
    }
}

void KnowledgeView::rebuild_reader() {
    reader_->clear_children();
    more_ = nullptr;
    ui::Ui& u = shell_.ui();
    auto* back = reader_->emplace<ui::Button>(u, "knowledge-back", shell_.t("knowledge.back"), ui::Button::Kind::subtle, ui::icon::back);
    back->width = Sizing::fit;
    back->on_click = [this] { close_reader(); };
    back->visible = split_->narrow() || !history_.empty();
    back_ = back;
    switch (reader_mode_) {
    case Reader::empty:
        reader_->emplace<ui::Label>(u, shell_.t("knowledge.reader_empty"), TextStyle::body, Paint::text_secondary, true, "knowledge-reader-empty");
        break;
    case Reader::editor: build_editor(*reader_); break;
    case Reader::imports: build_imports(*reader_); break;
    case Reader::item:
        if (item_.is_object()) build_item(*reader_);
        else text(*reader_, shell_.t("common.loading"), Paint::text_secondary);
        break;
    case Reader::fact:
    case Reader::entity:
    case Reader::review:
    case Reader::change:
        if (!detail_.is_object()) {
            text(*reader_, shell_.t("common.loading"), Paint::text_secondary, "knowledge-detail-loading");
        } else if (jbool(detail_, "unavailable")) {
            text(*reader_, shell_.t("knowledge.unavailable"), Paint::text_secondary, "knowledge-detail-unavailable");
        } else if (reader_mode_ == Reader::fact) {
            build_fact(*reader_);
        } else if (reader_mode_ == Reader::entity) {
            build_entity(*reader_);
        } else if (reader_mode_ == Reader::review) {
            build_review(*reader_);
        } else {
            build_change(*reader_);
        }
        break;
    }
}

void KnowledgeView::build_editor(Node& parent) {
    auto* box = parent.emplace<Node>("knowledge-note-editor");
    box->role = ui::Role::group;
    box->name = shell_.t(note_id_ ? "knowledge.edit_note" : "knowledge.new_note");
    box->gap = 8;
    box->emplace<ui::Label>(shell_.ui(), box->name, TextStyle::subtitle)->role = ui::Role::heading;
    if (note_origin_.is_object()) {
        box->emplace<ui::Label>(shell_.ui(),
                                shell_.t(jstr(note_origin_, "kind") == "chat" ? "knowledge.origin_chat" : "knowledge.origin_mail",
                                         {{"title", u16(jstr(note_origin_, "title"))}}),
                                TextStyle::caption, Paint::text_secondary, true, "knowledge-note-origin");
        if (!note_id_)  // a draft: nothing is stored yet
            box->emplace<ui::Label>(shell_.ui(), shell_.t("knowledge.draft_hint"), TextStyle::caption, Paint::text_secondary, true,
                                    "knowledge-note-draft-hint");
    }
    auto* title = box->emplace<ui::TextField>(shell_.ui(), "knowledge-note-title", shell_.t("knowledge.note_title"));
    title->set_text(note_title_);
    ui::TextField* tp = title;
    title->on_change = [this, tp] { note_title_ = tp->text(); };
    ui::TextField::Options o;
    o.multiline = true;
    o.min_lines = 10;
    o.max_lines = 30;
    auto* body = box->emplace<ui::TextField>(shell_.ui(), "knowledge-note-text", shell_.t("knowledge.note_text"), o);
    body->set_text(note_text_);
    ui::TextField* bp = body;
    body->on_change = [this, bp] { note_text_ = bp->text(); };
    auto* actions = row_box(*box);
    button(*actions, "knowledge-note-save", shell_.t("knowledge.save"), [this] { save_note(); }, ui::Button::Kind::primary);
    button(*actions, "knowledge-note-cancel", shell_.t("knowledge.cancel"), [this] {
        reader_mode_ = Reader::empty;
        rebuild();
    });
    if (note_id_) {
        const long long id = note_id_;
        button(*actions, "knowledge-note-delete", shell_.t("knowledge.delete"), [this, id] {
            ask_confirm("knowledge-delete-note", shell_.t("knowledge.delete_note_title"),
                        shell_.t("knowledge.delete_note_body", {{"name", note_title_.empty() ? shell_.t("knowledge.tab.notes") : note_title_}}),
                        shell_.t("knowledge.delete"), [this, id] {
                            act(methods::knowledge_note_delete, {{"id", id}}, [this](const json&) {
                                reader_mode_ = Reader::empty;
                                note_id_ = 0;
                                item_ = nullptr;
                                selected_.clear();
                                load_list();
                            });
                        });
        }, ui::Button::Kind::subtle);
    }
}

// Manage imports (D6): the imported folders, each with sharing and Remove, and the documents imported one by one.
void KnowledgeView::build_imports(Node& parent) {
    ui::Ui& u = shell_.ui();
    parent.emplace<ui::Label>(u, shell_.t("knowledge.folders"), TextStyle::subtitle, Paint::text, true, "knowledge-imports-title")->role =
        ui::Role::heading;
    auto* fl = parent.emplace<Node>("knowledge-folders");
    fl->role = ui::Role::list;
    fl->name = shell_.t("knowledge.folders");
    fl->gap = 2;
    if (!folders_.is_object()) {
        text(*fl, shell_.t("common.loading"), Paint::text_secondary);
        return;
    }
    const bool can_share = sharing_.is_object() && jbool(sharing_, "enabled");
    std::map<std::string, json> rules;
    if (sharing_.is_object())
        for (const auto& r : sharing_.value("rules", json::array())) rules[jstr(r, "folder")] = r.value("groups", json::array());
    const auto entry = [&](const std::string& id, const std::string& path, const std::u16string& state) {
        auto* line = row_box(*fl, id);
        line->role = ui::Role::list_item;
        line->padding = ui::Insets::xy(0, 6);
        auto* names = line->emplace<Node>();
        names->gap = 2;
        names->emplace<ui::Label>(u, leaf(path), TextStyle::body, Paint::text, false)->role = ui::Role::none;
        names->emplace<ui::Label>(u, u16(path) + (state.empty() ? u"" : u" · " + state), TextStyle::caption, Paint::text_secondary, true)->role =
            ui::Role::none;
        line->name = leaf(path) + u", " + u16(path) + (state.empty() ? u"" : u", " + state);
        return line;
    };
    const json folders = folders_.value("folders", json::array()), documents = folders_.value("documents", json::array());
    if (folders.empty() && documents.empty()) text(*fl, shell_.t("knowledge.imports_empty"), Paint::text_secondary, "knowledge-imports-empty");
    for (const auto& f : folders) {
        if (!f.is_string()) continue;
        const std::string path = f.get<std::string>();
        const auto rule = rules.find(path);
        auto* line = entry("knowledge-folder-row-" + path, path,
                           rule != rules.end() ? shell_.t("knowledge.folder_shared", {{"groups", joined(rule->second)}}) : std::u16string());
        if (rule != rules.end()) {
            auto* b = button(*line, "knowledge-folder-unshare-" + path, shell_.t("knowledge.unshare_folder"), [this, path] {
                act(methods::knowledge_unshare_folder, {{"path", path}}, [this](const json&) {
                    shell_.announce(shell_.t("knowledge.unshared"));
                    load_list();
                    load_sharing();
                });
            }, ui::Button::Kind::subtle);
            b->name = shell_.t("knowledge.unshare_folder") + u": " + u16(path);
        } else if (can_share) {
            auto* b = button(*line, "knowledge-folder-share-" + path, shell_.t("knowledge.share_folder"), [this, path] {
                ask_share("knowledge-share", u16(path), shell_.t("knowledge.folder_size"), [this, path](const std::vector<std::string>& g) {
                    act(methods::knowledge_share_folder, {{"path", path}, {"groups", g}}, [this](const json&) {
                        shell_.announce(shell_.t("knowledge.shared"));
                        load_list();
                        load_sharing();
                    });
                });
            }, ui::Button::Kind::subtle);
            b->name = shell_.t("knowledge.share_folder") + u" " + u16(path);
        }
        auto* r = button(*line, "knowledge-folder-remove-" + path, shell_.t("knowledge.remove"), [this, path] {
            ask_confirm("knowledge-remove-folder", shell_.t("knowledge.remove_folder_title"),
                        shell_.t("knowledge.remove_folder_body", {{"name", u16(path)}}), shell_.t("knowledge.remove"), [this, path] {
                            act(methods::knowledge_folder_remove, {{"path", path}}, [this](const json&) { load_list(); });
                        });
        }, ui::Button::Kind::subtle);
        r->name = shell_.t("knowledge.remove_named", {{"name", u16(path)}});
    }
    for (const auto& f : documents) {
        if (!f.is_string()) continue;
        const std::string path = f.get<std::string>();
        auto* line = entry("knowledge-document-row-" + path, path, {});
        auto* b = button(*line, "knowledge-document-remove-" + path, shell_.t("knowledge.remove"), [this, path] {
            act(methods::knowledge_document_remove, {{"path", path}}, [this](const json&) { load_list(); });
        }, ui::Button::Kind::subtle);
        b->name = shell_.t("knowledge.remove_named", {{"name", u16(path)}});
    }
}

// The reader (D5): title, meta line, the actions with More, the sharing state, the indexed text and collapsed Details.
void KnowledgeView::build_item(Node& parent) {
    ui::Ui& u = shell_.ui();
    const long long id = jint(item_, "id");
    const std::string source = jstr(item_, "source");
    const std::u16string title = u16(jstr(item_, "title"));
    auto* box = parent.emplace<Node>("knowledge-item");
    box->role = ui::Role::group;
    box->name = title;
    box->gap = 8;
    box->emplace<ui::Label>(u, title, TextStyle::subtitle, Paint::text, true, "knowledge-item-title")->role = ui::Role::heading;
    const std::u16string size = size_text(jint(item_, "size"));
    box->emplace<ui::Label>(u, shell_.t("knowledge.item_meta", {{"source", shell_.t("knowledge.tab." + source)}, {"date", shell_.date_of(jstr(item_, "date"))}, {"size", size}}),
                            TextStyle::caption, Paint::text_secondary, true, "knowledge-item-meta");
    if (jbool(item_, "pending"))
        box->emplace<ui::Label>(u, shell_.t("knowledge.pending"), TextStyle::caption, Paint::text_secondary, true, "knowledge-item-pending");
    // Opened from a citation: the cited excerpt first, with the revision it was cited from.
    if (cited_.is_object() && jint(cited_, "item_id") == id) {
        auto* ex = box->add(std::make_unique<ui::Card>(u, "knowledge-item-excerpt", shell_.t("knowledge.cited_excerpt")));
        Node& eb = static_cast<ui::Card*>(ex)->body();
        const long long rev = jint(cited_, "revision"), cur = jint(cited_, "current_revision");
        eb.emplace<ui::Label>(u, shell_.t(rev == cur ? "knowledge.revision_current" : "knowledge.revision_earlier",
                                          {{"revision", u16(std::to_string(rev))}}),
                              TextStyle::caption, Paint::text_secondary, true, "knowledge-item-excerpt-revision");
        text(eb, u16(jstr(cited_, "excerpt")), Paint::text, "knowledge-item-excerpt-text");
    }
    if (jstr(item_, "freshness") == "paused")
        text(*box, shell_.t("knowledge.file_indexing_paused"), Paint::warning, "knowledge-file-indexing-paused");
    else if (jstr(item_, "freshness") == "uncertain")
        text(*box, shell_.t("knowledge.file_freshness_uncertain"), Paint::warning, "knowledge-file-freshness-uncertain");

    const json* share = jobj(item_, "sharing");
    const std::string state = share ? jstr(*share, "state") : std::string();
    const bool shared = state == "shared" || state == "error" || state == "unsharing" || state == "unverified";
    // A note saved from mail or a Chat (add-save-as-note D4): where it came from, as a link while that still exists.
    const json origin = item_.value("origin", json(nullptr));
    std::u16string copied;
    if (origin.is_object()) {
        const bool chat = jstr(origin, "kind") == "chat";
        copied = shell_.t(chat ? "knowledge.share_copied_chat" : "knowledge.share_copied_mail");
        const std::u16string from = shell_.t(chat ? "knowledge.origin_chat" : "knowledge.origin_mail", {{"title", u16(jstr(origin, "title"))}});
        if (chat ? jbool(origin, "available") : jint(origin, "item_id") != 0) {
            auto* link = button(*box, "knowledge-item-origin", from, [this, origin] { open_origin(origin); }, ui::Button::Kind::subtle);
            link->role = ui::Role::link;
            link->enabled = true;
        } else {
            box->emplace<ui::Label>(u, from, TextStyle::caption, Paint::text_secondary, true, "knowledge-item-origin");
        }
    }
    auto* actions = row_box(*box, "knowledge-item-actions");
    actions->gap = 6;
    if (jbool(item_, "shareable") && sharing_.is_object() && jbool(sharing_, "enabled") && !shared)
        button(*actions, "knowledge-share", shell_.t("knowledge.share"), [this, id, title, size, copied] {
            ask_share("knowledge-share", title, size, [this, id](const std::vector<std::string>& g) {
                act(methods::knowledge_share, {{"item_id", id}, {"groups", g}}, [this, id](const json&) {
                    shell_.announce(shell_.t("knowledge.shared"));
                    open_item(id, selected_);
                    load_list();
                });
            }, copied);
        });
    // Save as note for a mail item (add-save-as-note D3).
    if (source == "mail" && save_as_note_)
        button(*actions, "knowledge-item-save-note", shell_.t("knowledge.save_as_note"), [this, id] { save_mail_as_note(id); });
    if (shared && state != "unsharing")
        button(*actions, "knowledge-unshare", shell_.t("knowledge.unshare"), [this, id] {
            act(methods::knowledge_unshare, {{"item_id", id}}, [this, id](const json&) {
                shell_.announce(shell_.t("knowledge.unshared"));
                open_item(id, selected_);
                load_list();
            });
        });
    if (item_.contains("note_id")) {
        const long long note = jint(item_, "note_id");
        button(*actions, "knowledge-item-edit-note", shell_.t("knowledge.edit_note"), [this, note] { open_note(note); });
    }
    more_ = actions->emplace<ui::IconButton>(u, "knowledge-item-more", ui::icon::more, shell_.t("knowledge.more"));
    more_->on_click = [this] { show_more_menu(); };
    more_->enabled = !actions_.busy();
    build_item_jumps(*box);

    // Sharing in one line.
    std::u16string line;
    Paint ink = Paint::text_secondary;
    if (!jbool(item_, "shareable")) {
        line = shell_.t("knowledge.not_shareable");
    } else if (!share || state == "withdrawn") {
        line = shell_.t("knowledge.private");
    } else if (state == "removed") {
        line = shell_.t("knowledge.share_removed", {{"reason", u16(jstr(*share, "error"))}});
        ink = Paint::warning;
    } else if (state == "unsharing") {
        line = shell_.t("knowledge.share_unsharing");
    } else if (state == "unverified") {
        line = shell_.t("knowledge.share_unverified");
        ink = Paint::warning;
    } else {
        line = shell_.t("knowledge.shared_with", {{"groups", joined(share->value("groups", json::array()))}});
        ink = Paint::text;
    }
    box->emplace<ui::Label>(u, line, TextStyle::caption, ink, true, "knowledge-item-sharing");
    if (state == "error")
        box->emplace<ui::Label>(u, shell_.t("knowledge.share_error", {{"reason", u16(jstr(*share, "error"))}}), TextStyle::caption, Paint::warning,
                                true, "knowledge-item-share-error");

    // Show extracted knowledge before the potentially long source text; it remains collapsible.
    build_details(*box, id);
    build_item_changes(*box, id);

    // The indexed text.
    std::string body = jstr(item_, "text");
    if (body.size() > 8000) body = utf8_truncate(body, 8000) + "…";
    auto* t = box->emplace<ui::Box>("knowledge-item-body", Paint::none, 0, Paint::none);
    t->role = ui::Role::group;
    t->name = shell_.t("knowledge.goto_content");
    t->padding = ui::Insets::xy(0, 8);
    t->emplace<ui::Label>(u, u16(body), TextStyle::body, Paint::text, true, "knowledge-item-text");

}

// Extracted knowledge: entities with rename, and facts with edit and delete.
void KnowledgeView::build_details(Node& parent, long long id) {
    ui::Ui& u = shell_.ui();
    const json ents = item_.value("entities", json::array());
    const json fl = item_.value("facts", json::array());
    const std::string extraction_state = jstr(item_, "extraction_state");
    const bool extraction_pending = extraction_state == "pending" || extraction_state == "delayed";
    auto* card = parent.add(std::make_unique<ui::Card>(u, "knowledge-item-details",
                                                       extraction_pending ? shell_.t("knowledge.details_pending") :
                                                           shell_.t("knowledge.details", {{"entities", shell_.count("knowledge.entity_count", static_cast<long long>(ents.size()))},
                                                                                          {"facts", shell_.count("knowledge.fact_count", static_cast<long long>(fl.size()))}}),
                                                       true, details_open_));
    auto* c = static_cast<ui::Card*>(card);
    c->on_expand = [this](bool on) { details_open_ = on; };
    Node& b = c->body();

    if (extraction_state == "delayed") text(b, shell_.t("knowledge.extraction_delayed"), Paint::warning, "knowledge-extraction-delayed");
    else if (extraction_pending) text(b, shell_.t("knowledge.extraction_pending"), Paint::text_secondary, "knowledge-extraction-pending");
    else if (extraction_state == "off") text(b, shell_.t("knowledge.extraction_off"), Paint::text_secondary, "knowledge-extraction-off");

    b.emplace<ui::Label>(u, shell_.t("knowledge.facts"), TextStyle::body_strong)->role = ui::Role::heading;
    auto* facts = b.emplace<Node>("knowledge-item-facts");
    facts->role = ui::Role::list;
    facts->name = shell_.t("knowledge.facts");
    facts->gap = 2;
    if (fl.empty() && !extraction_pending) text(*facts, shell_.t("knowledge.no_facts"), Paint::text_secondary, "knowledge-no-facts");
    for (const auto& f : fl) {
        const std::string kind = jstr(f, "kind");
        const long long fid = jint(f, "id");
        const std::string key = kind + "-" + std::to_string(fid);
        const std::u16string ftext = u16(jstr(f, "text"));
        const std::u16string what = kind == "user" ? shell_.t("knowledge.fact_user", {{"text", ftext}}) : ftext;
        auto* line = row_box(*facts, "knowledge-fact-" + key);
        line->role = ui::Role::list_item;
        line->name = what;
        auto* l = line->emplace<ui::Label>(u, what, TextStyle::body, Paint::text, true);
        l->role = ui::Role::none;
        l->padding.top = 6;
        auto* e = button(*line, "knowledge-fact-edit-" + key, shell_.t("knowledge.edit"), [this, kind, fid, ftext, id] {
            shell_.ask_text_value("knowledge-fact", shell_.t("knowledge.edit_fact_title"), shell_.t("knowledge.fact_label"), ftext,
                                  [this, kind, fid, id](const std::string& v) {
                                      act(methods::knowledge_fact_edit, {{"kind", kind}, {"id", fid}, {"text", v}}, [this, id](const json&) { refresh_item(id); });
                                  });
        }, ui::Button::Kind::subtle);
        e->name = shell_.t("knowledge.edit_named", {{"name", ftext}});
        auto* d = button(*line, "knowledge-fact-delete-" + key, shell_.t("knowledge.delete"), [this, kind, fid, id] {
            act(methods::knowledge_fact_delete, {{"kind", kind}, {"id", fid}}, [this, id](const json&) { refresh_item(id); });
        }, ui::Button::Kind::subtle);
        d->name = shell_.t("knowledge.delete_named", {{"name", ftext}});
        if (const long long fact_id = jint(f, "fact_id")) {
            auto* ev = button(*line, "knowledge-fact-evidence-" + key, shell_.t("knowledge.evidence"), [this, fact_id] {
                push_place();
                open_fact(fact_id);
            }, ui::Button::Kind::subtle);
            ev->name = shell_.t("knowledge.evidence_named", {{"name", ftext}});
            ev->enabled = true;
        }
        if (const std::string passage = jstr(f, "source_passage"); !passage.empty()) {
            auto* source = facts->add(std::make_unique<ui::Card>(u, "knowledge-fact-source-" + key,
                                                                 shell_.t("knowledge.source_passage"), true, false));
            text(static_cast<ui::Card*>(source)->body(), u16(passage), Paint::text_secondary, "knowledge-fact-passage-" + key);
        }
    }

    b.emplace<ui::Label>(u, shell_.t("knowledge.entities"), TextStyle::body_strong)->role = ui::Role::heading;
    auto* el = b.emplace<Node>("knowledge-item-entities");
    el->role = ui::Role::list;
    el->name = shell_.t("knowledge.entities");
    el->gap = 2;
    if (ents.empty() && !extraction_pending) text(*el, shell_.t("knowledge.no_entities"), Paint::text_secondary, "knowledge-no-entities");
    for (const auto& e : ents) {
        const long long eid = jint(e, "id");
        const std::string sid = std::to_string(eid);
        const std::u16string ename = u16(jstr(e, "name"));
        const std::u16string what = ename + u" (" + u16(jstr(e, "type")) + u")";
        auto* line = row_box(*el, "knowledge-entity-" + sid);
        line->role = ui::Role::list_item;
        line->name = what;
        auto* l = line->emplace<ui::Label>(u, what, TextStyle::body, Paint::text, true);
        l->role = ui::Role::none;
        l->padding.top = 6;
        auto* rb = button(*line, "knowledge-entity-rename-" + sid, shell_.t("knowledge.rename"), [this, eid, ename, id] {
            shell_.ask_text_value("knowledge-rename", shell_.t("knowledge.rename_title"), shell_.t("knowledge.name"), ename,
                                  [this, eid, id](const std::string& v) {
                                      act(methods::knowledge_entity_rename, {{"id", eid}, {"name", v}}, [this, id](const json&) { refresh_item(id); });
                                  });
        }, ui::Button::Kind::subtle);
        rb->name = shell_.t("knowledge.rename_named", {{"name", ename}});
        auto* ob = button(*line, "knowledge-entity-open-" + sid, shell_.t("knowledge.open"), [this, eid] {
            push_place();
            open_entity(eid);
        }, ui::Button::Kind::subtle);
        ob->name = shell_.t("knowledge.open_named", {{"name", ename}});
        ob->enabled = true;
    }
}


// ---- the workspace (task 10.1) -------------------------------------------------------------------------------------

namespace {

const char* const kSections[] = {"sources", "knowledge", "review", "sharing"};

std::u16string relation_text(const json& r) {
    if (const std::string t = jstr(r, "text"); !t.empty()) return u16(t);
    return u16(jstr(r, "subject") + " " + jstr(r, "predicate") + " " + jstr(r, "object"));
}

}  // namespace

void KnowledgeView::focus(const std::string& automation_id) {
    ui::Tree* t = Node::tree();
    if (!t) return;
    std::function<Node*(Node&)> find = [&](Node& n) -> Node* {
        if (n.automation_id() == automation_id && n.visible) return &n;
        for (const auto& c : n.children())
            if (Node* f = find(*c)) return f;
        return nullptr;
    };
    Node* n = find(*this);
    if (!n) return;
    t->scroll_into_view(*n);
    t->set_focus(n);
}

void KnowledgeView::set_section(const std::string& section) {
    if (section == section_ && !results_.is_object()) return;
    ++search_request_;
    results_ = nullptr;
    shown_query_.clear();
    section_ = section;
    shell_.set_knowledge_section(section);
    load_section();
    rebuild();
}

// The shown list of the section, or its next page (`more`), in pages of 50; a list or filter change replaces it.
void KnowledgeView::load_section(bool more) {
    std::weak_ptr<int> alive = alive_;
    const std::string section = section_, scope = knowledge_scope_, kind = review_kind_;
    const size_t request = ++section_request_;
    const auto fetch = [&](contract::Method method, json params, json* into, const char* key, const char* cursor) {
        if (more) {
            if (!into->is_object() || !into->contains("next")) return;
            params[cursor] = (*into)["next"];
        } else {
            *into = nullptr;
        }
        const std::string list = key;
        shell_.call(method, params, [this, alive, section, scope, kind, request, into, list, more](Result<json> r) {
            if (!alive.lock() || section != section_ || scope != knowledge_scope_ || kind != review_kind_ || request != section_request_) return;
            if (!r) {
                error_ = u16(r.error().message);
                if (!into->is_object()) *into = json{{list, json::array()}};
            } else if (more && into->is_object()) {
                json& items = (*into)[list];
                for (const auto& x : r->value(list, json::array())) items.push_back(x);
                if (r->contains("next")) (*into)["next"] = (*r)["next"];
                else into->erase("next");
            } else {
                *into = *r;
            }
            rebuild();
        });
    };
    if (section == "knowledge") {
        if (!more)
            shell_.call(methods::knowledge_categories, json::object(), [this, alive](Result<json> r) {
                if (!alive.lock()) return;
                categories_ = r ? *r : json{{"categories", json::array()}};
                rebuild();
            });
        if (scope == "entities") fetch(methods::knowledge_entities, {{"query", ""}, {"limit", 50}}, &entities_, "entities", "after");
        else if (scope == "all") fetch(methods::knowledge_facts, {{"limit", 50}}, &facts_, "facts", "before");
        else if (scope == "low") fetch(methods::knowledge_facts, {{"limit", 50}, {"importance", "low"}}, &facts_, "facts", "before");
        else if (scope.rfind("c", 0) == 0) fetch(methods::knowledge_facts, {{"limit", 50}, {"category", std::atoll(scope.c_str() + 1)}}, &facts_, "facts", "before");
    } else if (section == "review") {
        if (kind == "changes") fetch(methods::knowledge_changes, {{"limit", 50}}, &review_changes_, "items", "before");
        else if (kind == "categories") {
            fetch(methods::knowledge_category_suggestions, {{"limit", 50}}, &suggestions_, "items", "after");
            // New names are few (bounded by the store), so they come in one page above the assignments.
            if (!more) {
                category_names_ = nullptr;
                shell_.call(methods::knowledge_category_names, {{"limit", 20}}, [this, alive, request](Result<json> r) {
                    if (!alive.lock() || request != section_request_) return;
                    category_names_ = r ? *r : json{{"items", json::array()}};
                    rebuild();
                });
            }
        }
        else fetch(methods::knowledge_reviews, {{"limit", 50}}, &reviews_, "items", "after");
    } else if (section == "sharing") {
        load_sharing();
    }
}

void KnowledgeView::rebuild_sections() {
    sections_->clear_children();
    for (const char* s : kSections) {
        const std::string section = s;
        const bool on = section == section_ && !results_.is_object();
        std::u16string label = shell_.t("knowledge.section." + section);
        auto* b = sections_->emplace<TabButton>(shell_.ui(), "knowledge-section-" + section, label, on);
        b->on_click = [this, section] { set_section(section); };
        b->name = on ? shell_.t("knowledge.tab_selected", {{"name", label}}) : label;
        b->enabled = true;
    }
}

void KnowledgeView::list_chip(Node& parent, const std::string& id, const std::u16string& label, bool on, std::function<void()> f) {
    auto* b = parent.emplace<TabButton>(shell_.ui(), id, label, on);
    b->on_click = std::move(f);
    b->name = on ? shell_.t("knowledge.tab_selected", {{"name", label}}) : label;
    b->enabled = true;
}

void KnowledgeView::more_button(const json& page) {
    if (!page.is_object() || !page.contains("next")) return;
    auto* b = button(*list_, "knowledge-list-more", shell_.t("knowledge.load_more"), [this] { load_section(true); }, ui::Button::Kind::subtle);
    b->enabled = true;
}

void KnowledgeView::build_section_list() {
    ui::Ui& u = shell_.ui();
    const auto loading = [&] { text(*list_, shell_.t("common.loading"), Paint::text_secondary); };
    const auto top = [this] {
        history_.clear();
        cited_ = nullptr;
    };
    if (section_ == "knowledge") return build_knowledge_list();
    if (section_ == "review") return build_review_list();
    // Sharing: the shared items, each opening its item, and the shared folders.
    list_->name = shell_.t("knowledge.section.sharing");
    if (!sharing_.is_object()) return loading();
    const json items = sharing_.value("items", json::array()), rules = sharing_.value("rules", json::array());
    const json pubs = publications_.is_object() ? publications_.value("publications", json::array()) : json::array();
    if (items.empty() && rules.empty() && pubs.empty())
        text(*list_, shell_.t("knowledge.nothing_shared"), Paint::text_secondary, "knowledge-nothing-shared");
    // Category publications: the published version, what waits for review and what is not yet removed from the server.
    size_t pn = 0;
    for (const auto& pj : pubs) {
        const std::string sid = std::to_string(pn++), id = jstr(pj, "publication_id"), state = jstr(pj, "state");
        const std::u16string title = u16(jstr(pj, "title"));
        const auto n = [&](long long v) { return u16(std::to_string(v)); };
        std::u16string meta;
        if (state == "published")
            meta = shell_.t("knowledge.publication.meta", {{"groups", joined(pj.value("groups", json::array()))}, {"n", n(jint(pj, "entries"))}});
        else if (state == "withdrawing") meta = shell_.t("knowledge.publication.withdrawing");
        else if (state == "removed") meta = shell_.t("knowledge.publication.removed", {{"reason", u16(jstr(pj, "removal"))}});
        else meta = shell_.t("knowledge.publication.withdrawn");
        auto* row = list_->add(std::make_unique<Row>(u, "knowledge-publication-" + sid, title + u" · " + meta, false, std::function<void()>()));
        row->emplace<ui::Label>(u, title, TextStyle::body, Paint::text, false)->role = ui::Role::none;
        row->emplace<ui::Label>(u, meta, TextStyle::caption, Paint::text_secondary, true)->role = ui::Role::none;
        if (const size_t pending = pj.value("withdrawing", json::array()).size())
            text(*list_, shell_.t("knowledge.publication.pending", {{"n", n(static_cast<long long>(pending))}}), Paint::warning,
                 "knowledge-publication-pending-" + sid);
        if (jint(pj, "new") > 0) text(*list_, shell_.t("knowledge.publication.new", {{"n", n(jint(pj, "new"))}}), Paint::text_secondary, "knowledge-publication-new-" + sid);
        if (pj.contains("error"))
            text(*list_, shell_.t("knowledge.publication.error", {{"error", u16(jstr(pj, "error"))}}), Paint::text_secondary, "knowledge-publication-error-" + sid);
        if (state == "published" || state == "withdrawn") {
            auto* b = button(*list_, "knowledge-publication-review-" + sid, shell_.t("knowledge.publication.review"), [this, pj] { start_publish(0, pj); },
                             ui::Button::Kind::subtle);
            b->name = shell_.t("knowledge.publication.review_named", {{"title", title}});
            b->enabled = true;
        }
        if (state == "published") {
            auto* b = button(*list_, "knowledge-publication-withdraw-" + sid, shell_.t("knowledge.publication.withdraw"),
                             [this, id, title] { withdraw_publication(id, title); }, ui::Button::Kind::subtle);
            b->name = shell_.t("knowledge.publication.withdraw_named", {{"title", title}});
            b->enabled = true;
        }
    }
    for (const auto& it : items) {
        const long long id = jint(it, "item_id");
        const std::string key = std::to_string(id);
        const std::u16string title = u16(jstr(it, "title"));
        const std::string state = jstr(it, "state");
        std::u16string meta = shell_.t("knowledge.shared_with", {{"groups", joined(it.value("groups", json::array()))}});
        if (state != "shared") meta += u" · " + shell_.t("knowledge.share_state." + state);
        std::function<void()> open;
        if (id) open = [this, id, key, top] {
            top();
            open_item(id, key);
        };
        auto* row = list_->add(std::make_unique<Row>(u, "knowledge-shared-row-" + (id ? key : jstr(it, "ext_id")), title + u" · " + meta,
                                                     id && reader_mode_ == Reader::item && selected_ == key, std::move(open)));
        row->emplace<ui::Label>(u, title, TextStyle::body, Paint::text, false)->role = ui::Role::none;
        row->emplace<ui::Label>(u, meta, TextStyle::caption, Paint::text_secondary, true)->role = ui::Role::none;
    }
    int n = 0;
    for (const auto& r : rules) {
        const std::string folder = jstr(r, "folder");
        const std::u16string meta = shell_.t("knowledge.folder_shared", {{"groups", joined(r.value("groups", json::array()))}});
        auto* row = list_->add(std::make_unique<Row>(u, "knowledge-shared-folder-" + std::to_string(n++), leaf(folder) + u" · " + meta, false,
                                                     std::function<void()>()));
        row->emplace<ui::Label>(u, leaf(folder), TextStyle::body, Paint::text, false)->role = ui::Role::none;
        row->emplace<ui::Label>(u, meta, TextStyle::caption, Paint::text_secondary, true)->role = ui::Role::none;
    }
}

void KnowledgeView::push_place() {
    if (reader_mode_ == Reader::empty || reader_mode_ == Reader::editor || reader_mode_ == Reader::imports) return;
    Place p;
    p.mode = reader_mode_;
    p.id = reader_mode_ == Reader::item ? jint(item_, "id") : detail_id_;
    p.selected = selected_;
    p.cited = reader_mode_ == Reader::item ? cited_ : json(nullptr);
    p.scroll = reader_->scroll_y();
    if (!p.id) return;
    history_.push_back(std::move(p));
    if (history_.size() > 50) history_.erase(history_.begin());
}

void KnowledgeView::restore(const Place& p) {
    selected_ = p.selected;
    pending_scroll_ = p.scroll;
    switch (p.mode) {
    case Reader::item:
        cited_ = p.cited;
        open_item(p.id, p.selected);
        break;
    case Reader::fact: open_fact(p.id); break;
    case Reader::entity: open_entity(p.id); break;
    case Reader::review: open_review(p.id); break;
    case Reader::change: open_change(p.id); break;
    default: rebuild(); break;
    }
}

void KnowledgeView::load_detail(contract::Method method, const json& params, Reader mode, long long id) {
    if (reader_mode_ != mode || detail_id_ != id) {
        detail_ = nullptr;
        review_history_ = nullptr;
    }
    reader_mode_ = mode;
    detail_id_ = id;
    item_ = nullptr;
    const size_t request = ++detail_request_;
    std::weak_ptr<int> alive = alive_;
    shell_.call(method, params, [this, alive, mode, id, request](Result<json> r) {
        if (!alive.lock() || reader_mode_ != mode || detail_id_ != id || request != detail_request_) return;
        detail_ = r ? *r : json{{"unavailable", true}};
        rebuild();
    });
    rebuild();
}

void KnowledgeView::open_fact(long long fact_id) {
    if (reader_mode_ != Reader::fact || detail_id_ != fact_id) fact_categories_ = nullptr;
    load_detail(methods::knowledge_fact, {{"id", fact_id}}, Reader::fact, fact_id);
    load_fact_categories(fact_id);
}
void KnowledgeView::open_entity(long long entity_id) { load_detail(methods::knowledge_entity, {{"id", entity_id}}, Reader::entity, entity_id); }
void KnowledgeView::open_review(long long review_id) { load_detail(methods::knowledge_review, {{"id", review_id}}, Reader::review, review_id); }
void KnowledgeView::open_change(long long report_id) {
    load_detail(methods::knowledge_change, {{"id", report_id}, {"limit", 200}}, Reader::change, report_id);
}

void KnowledgeView::open_cited(const json& citation) {
    const long long id = jint(citation, "item_id");
    if (!id) return;
    push_place();
    cited_ = citation;
    open_item(id, selected_);
}

void KnowledgeView::load_item_changes(long long item_id) {
    if (item_changes_of_ != item_id) item_changes_ = nullptr;
    item_changes_of_ = item_id;
    const size_t request = ++changes_request_;
    std::weak_ptr<int> alive = alive_;
    shell_.call(methods::knowledge_changes, {{"item_id", item_id}, {"limit", 20}}, [this, alive, item_id, request](Result<json> r) {
        if (!alive.lock() || item_changes_of_ != item_id || request != changes_request_) return;
        item_changes_ = r ? *r : json{{"items", json::array()}};
        rebuild();
    });
}

void KnowledgeView::build_item_jumps(Node& parent) {
    auto* bar = row_box(parent, "knowledge-item-goto");
    bar->role = ui::Role::group;
    bar->name = shell_.t("knowledge.goto");
    bar->gap = 4;
    const std::pair<const char*, const char*> jumps[] = {{"content", "knowledge-item-body"},
                                                         {"knowledge", "knowledge-item-details"},
                                                         {"changes", "knowledge-item-changes"},
                                                         {"sharing", "knowledge-item-sharing"}};
    for (const auto& [jump, target] : jumps) {
        const std::string to = target;
        auto* b = button(*bar, std::string("knowledge-item-goto-") + jump, shell_.t(std::string("knowledge.goto_") + jump), [this, to] { focus(to); },
                         ui::Button::Kind::subtle);
        b->role = ui::Role::link;
        b->enabled = true;
    }
}

// The item's revisions with what each changed (Source change reports); each opens its report.
void KnowledgeView::build_item_changes(Node& parent, long long id) {
    ui::Ui& u = shell_.ui();
    const json* list = item_changes_of_ == id ? jobj(item_changes_, "items") : nullptr;
    const long long n = list && list->is_array() ? static_cast<long long>(list->size()) : 0;
    auto* card = parent.add(std::make_unique<ui::Card>(u, "knowledge-item-changes",
                                                       list ? shell_.t("knowledge.changes_title", {{"count", shell_.count("knowledge.revision_count", n)}})
                                                            : shell_.t("knowledge.changes"),
                                                       true, true));
    Node& b = static_cast<ui::Card*>(card)->body();
    auto* rows = b.emplace<Node>("knowledge-item-change-list");
    rows->role = ui::Role::list;
    rows->name = shell_.t("knowledge.changes");
    rows->gap = 2;
    if (!list || !list->is_array()) {
        text(*rows, shell_.t("common.loading"), Paint::text_secondary);
        return;
    }
    if (list->empty()) text(*rows, shell_.t("knowledge.no_changes"), Paint::text_secondary, "knowledge-no-changes");
    for (const auto& r : *list) {
        const long long rid = jint(r, "id");
        const json p = r.value("passages", json::object()), f = r.value("facts", json::object());
        std::u16string label = shell_.t("knowledge.change_row", {{"revision", u16(std::to_string(jint(r, "revision")))},
                                                                 {"added", u16(std::to_string(jint(p, "added")))},
                                                                 {"removed", u16(std::to_string(jint(p, "removed")))}});
        label += u" · " + (jbool(f, "counted") ? shell_.t("knowledge.change_lost", {{"n", u16(std::to_string(jint(f, "lost_support")))}})
                                               : shell_.t("knowledge.change_counting"));
        auto* row = button(*rows, "knowledge-change-row-" + std::to_string(rid), label, [this, rid] {
            push_place();
            open_change(rid);
        }, ui::Button::Kind::subtle);
        row->role = ui::Role::link;
        row->enabled = true;
    }
    // Older revisions in pages.
    if (item_changes_.contains("next")) {
        auto* more = button(b, "knowledge-item-changes-more", shell_.t("knowledge.load_more"), [this, id] {
            std::weak_ptr<int> alive = alive_;
            const size_t request = ++changes_request_;
            shell_.call(methods::knowledge_changes, {{"item_id", id}, {"limit", 20}, {"before", item_changes_["next"]}}, [this, alive, id, request](Result<json> r) {
                if (!alive.lock() || item_changes_of_ != id || request != changes_request_ || !r) return;
                for (const auto& x : r->value("items", json::array())) item_changes_["items"].push_back(x);
                if (r->contains("next")) item_changes_["next"] = (*r)["next"];
                else item_changes_.erase("next");
                rebuild();
            });
        }, ui::Button::Kind::subtle);
        more->enabled = true;
    }
}

// One excerpt: its item and revision, the text, and Open, which shows it in its item.
void KnowledgeView::build_citation(Node& parent, const json& c, const std::string& id) {
    ui::Ui& u = shell_.ui();
    auto* box = parent.emplace<ui::Box>("knowledge-citation-" + id, Paint::none, 0, Paint::border);
    box->role = ui::Role::group;
    box->padding = ui::Insets::xy(10, 8);
    box->gap = 4;
    const std::u16string title = u16(jstr(c, "title"));
    box->name = title;
    const long long rev = jint(c, "revision"), cur = jint(c, "current_revision");
    std::u16string meta = shell_.t("knowledge.tab." + jstr(c, "source")) + u" · " +
                          shell_.t(rev == cur ? "knowledge.revision_current" : "knowledge.revision_earlier", {{"revision", u16(std::to_string(rev))}});
    if (const std::string s = jstr(c, "support"); !s.empty()) meta += u" · " + shell_.t("knowledge.support." + s);
    box->emplace<ui::Label>(u, title, TextStyle::body_strong, Paint::text, true)->role = ui::Role::none;
    box->emplace<ui::Label>(u, meta, TextStyle::caption, Paint::text_secondary, true)->role = ui::Role::none;
    text(*box, u16(jstr(c, "excerpt")), Paint::text, "knowledge-citation-excerpt-" + id);
    auto* open = button(*box, "knowledge-citation-open-" + id, shell_.t("knowledge.open_in_item"), [this, c] { open_cited(c); },
                        ui::Button::Kind::subtle);
    open->name = shell_.t("knowledge.open_named", {{"name", title}});
    open->enabled = true;
}

void KnowledgeView::build_fact(Node& parent) {
    ui::Ui& u = shell_.ui();
    auto* box = parent.emplace<Node>("knowledge-fact-reader");
    box->role = ui::Role::group;
    box->gap = 8;
    const std::u16string title = relation_text(detail_);
    box->name = title;
    box->emplace<ui::Label>(u, title, TextStyle::subtitle, Paint::text, true, "knowledge-fact-title")->role = ui::Role::heading;
    const std::string state = jstr(detail_, "state");
    box->emplace<ui::Label>(u, shell_.t("knowledge.fact_state." + state), TextStyle::caption,
                            state == "current" ? Paint::text_secondary : Paint::warning, true, "knowledge-fact-state");
    // The statement is the fact in one sentence; the excerpt below stays the evidence (add-knowledge-salience D3).
    if (const std::string statement = jstr(detail_, "statement"); !statement.empty())
        box->emplace<ui::Label>(u, u16(statement), TextStyle::body, Paint::text, true, "knowledge-fact-statement");
    // Standing In The Knowledge View: how far the fact can be relied on and why, in words (add-knowledge-trust D7).
    const std::string standing = jstr(detail_, "standing");
    if (u.strings.has("knowledge.standing." + standing)) {
        std::u16string line = shell_.t("knowledge.standing." + standing);
        for (const auto& reason : detail_.value("standing_reasons", json::array()))
            if (reason.is_string() && u.strings.has("knowledge.standing_reason." + reason.get<std::string>()))
                line += u" \u00B7 " + shell_.t("knowledge.standing_reason." + reason.get<std::string>());
        box->emplace<ui::Label>(u, line, TextStyle::caption, standing == "strong" || standing == "usable" ? Paint::text_secondary : Paint::warning, true,
                                "knowledge-fact-standing");
        if (const std::string author = jstr(detail_, "author"); !author.empty())
            box->emplace<ui::Label>(u, shell_.t("knowledge.said_by", {{"author", u16(author)}}), TextStyle::caption, Paint::text_secondary, true,
                                    "knowledge-fact-author");
    }
    // Importance is a level, and the user can mark a fact important or unimportant; neither deletes it (design D6).
    if (const long long relation = jint(detail_, "relation_id"); relation) {
        const std::string level = jstr(detail_, "importance");
        box->emplace<ui::Label>(u, shell_.t("knowledge.importance." + (level.empty() ? std::string("normal") : level)), TextStyle::caption,
                                Paint::text_secondary, true, "knowledge-fact-importance");
        const long long fact = jint(detail_, "fact_id");
        auto* marks = box->emplace<Node>("knowledge-fact-marks");
        marks->role = ui::Role::group;
        marks->gap = 6;
        const auto mark = [this, relation, fact](const char* to_level) {
            act(methods::knowledge_fact_importance, {{"id", relation}, {"level", to_level}}, [this, fact](const json&) { open_fact(fact); });
        };
        auto* up = button(*marks, "knowledge-fact-mark-important", shell_.t("knowledge.mark_important"), [mark] { mark("high"); },
                          ui::Button::Kind::subtle);
        up->name = shell_.t("knowledge.mark_important_named", {{"fact", title}});
        up->enabled = true;
        auto* down = button(*marks, "knowledge-fact-mark-unimportant", shell_.t("knowledge.mark_unimportant"), [mark] { mark("low"); },
                            ui::Button::Kind::subtle);
        down->name = shell_.t("knowledge.mark_unimportant_named", {{"fact", title}});
        down->enabled = true;
        // A low-importance fact can also be forgotten; marking it important restores it to current answers.
        if (level == "low" || standing == "set_aside") {
            auto* forget = button(*marks, "knowledge-fact-forget", shell_.t("knowledge.forget_fact"), [this, relation] {
                act(methods::knowledge_fact_delete, {{"kind", "relation"}, {"id", relation}}, [this](const json&) {
                    close_reader();
                    load_section();
                });
            }, ui::Button::Kind::subtle);
            forget->name = shell_.t("knowledge.forget_fact_named", {{"fact", title}});
            forget->enabled = true;
        }
    }
    const std::string from = jstr(detail_, "valid_from"), to = jstr(detail_, "valid_to");
    if (!from.empty() || !to.empty())
        box->emplace<ui::Label>(u, shell_.t("knowledge.valid", {{"from", from.empty() ? u"…" : shell_.date_of(from)}, {"to", to.empty() ? u"…" : shell_.date_of(to)}}),
                                TextStyle::caption, Paint::text_secondary, true, "knowledge-fact-valid");
    if (const json cats = detail_.value("categories", json::array()); !cats.empty())
        box->emplace<ui::Label>(u, shell_.t("knowledge.categories_line", {{"names", joined(cats)}}), TextStyle::caption, Paint::text_secondary, true,
                                "knowledge-fact-categories");
    build_fact_categories(*box, jint(detail_, "fact_id"));

    box->emplace<ui::Label>(u, shell_.t("knowledge.evidence"), TextStyle::body_strong)->role = ui::Role::heading;
    auto* cl = box->emplace<Node>("knowledge-fact-citations");
    cl->role = ui::Role::list;
    cl->name = shell_.t("knowledge.evidence");
    cl->gap = 6;
    int n = 0;
    for (const auto& c : detail_.value("citations", json::array())) build_citation(*cl, c, std::to_string(n++));

    const json disputes = detail_.value("disputes", json::array());
    if (disputes.empty()) return;
    box->emplace<ui::Label>(u, shell_.t("knowledge.disputes"), TextStyle::body_strong)->role = ui::Role::heading;
    auto* dl = box->emplace<Node>("knowledge-fact-disputes");
    dl->role = ui::Role::list;
    dl->name = shell_.t("knowledge.disputes");
    dl->gap = 2;
    for (const auto& d : disputes) {
        const long long rid = jint(d, "review_id");
        auto* b = button(*dl, "knowledge-fact-dispute-" + std::to_string(rid),
                         shell_.t("knowledge.dispute_row", {{"other", relation_text(d["other"])},
                                                            {"state", shell_.t("knowledge.review_state." + jstr(d, "state"))}}),
                         [this, rid] {
                             push_place();
                             open_review(rid);
                         }, ui::Button::Kind::subtle);
        b->role = ui::Role::link;
        b->enabled = true;
    }
}

void KnowledgeView::build_entity(Node& parent) {
    ui::Ui& u = shell_.ui();
    auto* box = parent.emplace<Node>("knowledge-entity-reader");
    box->role = ui::Role::group;
    box->gap = 8;
    const std::u16string ename = u16(jstr(detail_, "name"));
    box->name = ename;
    box->emplace<ui::Label>(u, ename, TextStyle::subtitle, Paint::text, true, "knowledge-entity-title")->role = ui::Role::heading;
    std::u16string meta = u16(jstr(detail_, "type"));
    for (const char* k : {"title", "department", "email"})
        if (const std::string v = jstr(detail_, k); !v.empty()) meta += u" · " + u16(v);
    box->emplace<ui::Label>(u, meta, TextStyle::caption, Paint::text_secondary, true, "knowledge-entity-meta");

    box->emplace<ui::Label>(u, shell_.t("knowledge.facts"), TextStyle::body_strong)->role = ui::Role::heading;
    auto* fl = box->emplace<Node>("knowledge-entity-facts");
    fl->role = ui::Role::list;
    fl->name = shell_.t("knowledge.facts");
    fl->gap = 2;
    const json rels = detail_.value("relations", json::array()), facts = detail_.value("facts", json::array());
    if (rels.empty() && facts.empty()) text(*fl, shell_.t("knowledge.no_facts"), Paint::text_secondary, "knowledge-entity-no-facts");
    for (const auto& r : rels) {
        const long long fid = jint(r, "fact_id");
        std::u16string label = relation_text(r);
        if (jstr(r, "state") == "disputed") label += u" · " + shell_.t("knowledge.fact_state.disputed");
        if (!fid) {
            text(*fl, label, Paint::text);
            continue;
        }
        auto* b = button(*fl, "knowledge-entity-fact-" + std::to_string(fid), label, [this, fid] {
            push_place();
            open_fact(fid);
        }, ui::Button::Kind::subtle);
        b->role = ui::Role::link;
        b->enabled = true;
    }
    for (const auto& f : facts)
        text(*fl, shell_.t("knowledge.fact_user", {{"text", u16(jstr(f, "text"))}}), Paint::text, "knowledge-entity-user-fact-" + std::to_string(jint(f, "id")));
}

void KnowledgeView::build_review(Node& parent) {
    ui::Ui& u = shell_.ui();
    const long long rid = jint(detail_, "review_id");
    const std::string state = jstr(detail_, "state");
    auto* box = parent.emplace<Node>("knowledge-review-reader");
    box->role = ui::Role::group;
    box->name = shell_.t("knowledge.review_title");
    box->gap = 8;
    box->emplace<ui::Label>(u, shell_.t("knowledge.review_title"), TextStyle::subtitle, Paint::text, true, "knowledge-review-title")->role =
        ui::Role::heading;
    std::u16string status = shell_.t("knowledge.review_state." + state);
    if (const std::string d = jstr(detail_, "decision"); !d.empty()) {
        status += u" · " + shell_.t("knowledge.decision." + d);
        if (const std::string why = jstr(detail_, "reason"); !why.empty()) status += u" · " + u16(why);
    }
    box->emplace<ui::Label>(u, status, TextStyle::caption, Paint::text_secondary, true, "knowledge-review-state");
    if (const std::string e = jstr(detail_, "explanation"); !e.empty()) text(*box, u16(e), Paint::text, "knowledge-review-explanation");

    for (const char* side : {"left", "right"}) {
        const json s = detail_.value(side, json::object());
        auto* sb = box->emplace<Node>(std::string("knowledge-review-") + side);
        sb->role = ui::Role::group;
        sb->name = shell_.t(std::string("knowledge.review_") + side);
        sb->gap = 4;
        sb->emplace<ui::Label>(u, sb->name, TextStyle::body_strong)->role = ui::Role::heading;
        text(*sb, relation_text(s), Paint::text, std::string("knowledge-review-fact-") + side);
        if (const json* c = jobj(s, "citation")) build_citation(*sb, *c, side);
        const long long fid = jint(s, "fact_id");
        auto* ob = button(*sb, std::string("knowledge-review-open-") + side, shell_.t("knowledge.open_fact"), [this, fid] {
            push_place();
            open_fact(fid);
        }, ui::Button::Kind::subtle);
        ob->name = shell_.t("knowledge.open_named", {{"name", relation_text(s)}});
    }

    auto* actions = row_box(*box, "knowledge-review-actions");
    actions->gap = 6;
    if (state == "needs_recheck") {
        text(*box, shell_.t("knowledge.review_rechecking"), Paint::text_secondary, "knowledge-review-rechecking");
    } else {
        if (state == "open" || state == "deferred")
            for (const char* d : {"keep_both", "prefer_left", "prefer_right", "defer"}) {
                const std::string decision = d;
                if (state == "deferred" && decision == "defer") continue;
                std::string id = decision;
                std::replace(id.begin(), id.end(), '_', '-');
                button(*actions, "knowledge-review-" + id, shell_.t("knowledge.decision." + decision) + u"…",
                       [this, rid, decision] { ask_decision(rid, decision); }, ui::Button::Kind::standard);
            }
        if (state == "resolved" || state == "deferred") {
            const long long generation = jint(detail_, "generation");
            button(*actions, "knowledge-review-reopen", shell_.t("knowledge.reopen"), [this, rid, generation] {
                act(methods::knowledge_review_reopen, {{"id", rid}, {"generation", generation}}, [this, rid](const json&) {
                    shell_.announce(shell_.t("knowledge.reopened"));
                    open_review(rid);
                    if (section_ == "review") load_section();
                });
            });
        }
    }
    button(*actions, "knowledge-review-history", shell_.t("knowledge.review_history"), [this, rid] {
        act(methods::knowledge_review_history, {{"id", rid}}, [this](const json& r) { review_history_ = r; });
    }, ui::Button::Kind::subtle);
    if (review_history_.is_object() && jint(review_history_, "review_id") == rid) {
        auto* hl = box->emplace<Node>("knowledge-review-history-list");
        hl->role = ui::Role::list;
        hl->name = shell_.t("knowledge.review_history");
        hl->gap = 2;
        const json ds = review_history_.value("decisions", json::array());
        if (ds.empty()) text(*hl, shell_.t("knowledge.no_decisions"), Paint::text_secondary, "knowledge-review-no-decisions");
        int n = 0;
        for (const auto& d : ds) {
            std::u16string line = shell_.t("knowledge.decision." + jstr(d, "decision"));
            if (const std::string why = jstr(d, "reason"); !why.empty()) line += u" · " + u16(why);
            text(*hl, line, Paint::text_secondary, "knowledge-review-decision-" + std::to_string(n++));
        }
    }
}

// Deciding asks for the reason; preferring one side needs one (User Resolution Of Inconsistencies).
void KnowledgeView::ask_decision(long long review_id, const std::string& decision) {
    const long long generation = jint(detail_, "generation");
    const bool required = decision == "prefer_left" || decision == "prefer_right";
    auto d = std::make_unique<ui::Dialog>(shell_.ui(), "knowledge-decide", shell_.t("knowledge.decision." + decision));
    d->body().emplace<ui::Label>(shell_.ui(), shell_.t("knowledge.decide_body." + decision), TextStyle::body, Paint::text, true, "knowledge-decide-body");
    ui::TextField::Options o;
    o.placeholder = shell_.t(required ? "knowledge.reason_required" : "knowledge.reason_optional");
    auto* reason = d->body().emplace<ui::TextField>(shell_.ui(), "knowledge-decide-reason", shell_.t("knowledge.reason"), o);
    auto* missing = d->body().emplace<ui::Label>(shell_.ui(), u"", TextStyle::caption, Paint::error, true, "knowledge-decide-missing");
    ui::Dialog* dp = d.get();
    d->add_button("knowledge-decide-cancel", shell_.t("knowledge.cancel"), ui::Button::Kind::standard, [dp] { dp->close(); });
    auto commit = [this, dp, reason, missing, required, review_id, decision, generation] {
        const std::string why = ui::to_utf8(reason->text());
        if (required && ui::blank16(reason->text())) {
            missing->set_text(shell_.t("knowledge.reason_missing"));
            shell_.announce(shell_.t("knowledge.reason_missing"));
            return;
        }
        dp->close();
        act(methods::knowledge_review_decide, {{"id", review_id}, {"decision", decision}, {"reason", why}, {"generation", generation}},
            [this, review_id](const json&) {
                shell_.announce(shell_.t("knowledge.decided"));
                open_review(review_id);
                if (section_ == "review") load_section();
            });
    };
    // Enter in the reason decides, as the default button would; Escape cancels (the dialog).
    reason->on_key_down = [commit](const ui::KeyEvent& e) {
        if (e.key != ui::kKeyEnter || e.shift || e.ctrl || e.alt) return false;
        commit();
        return true;
    };
    d->add_button("knowledge-decide-ok", shell_.t("knowledge.decide"), ui::Button::Kind::primary, commit);
    shell_.window().modal().show(std::move(d));
    shell_.window().render();
    if (ui::Tree* t = reason->tree()) t->set_focus(reason);
}

void KnowledgeView::build_change(Node& parent) {
    ui::Ui& u = shell_.ui();
    auto* box = parent.emplace<Node>("knowledge-change-reader");
    box->role = ui::Role::group;
    box->gap = 8;
    const std::u16string title = shell_.t("knowledge.change_title", {{"title", u16(jstr(detail_, "title"))},
                                                                     {"revision", u16(std::to_string(jint(detail_, "revision")))}});
    box->name = title;
    box->emplace<ui::Label>(u, title, TextStyle::subtitle, Paint::text, true, "knowledge-change-title")->role = ui::Role::heading;
    const json p = detail_.value("passages", json::object()), f = detail_.value("facts", json::object());
    text(*box, shell_.t("knowledge.change_passages", {{"added", u16(std::to_string(jint(p, "added")))},
                                                      {"kept", u16(std::to_string(jint(p, "kept")))},
                                                      {"redated", u16(std::to_string(jint(p, "redated")))},
                                                      {"rechecked", u16(std::to_string(jint(p, "rechecked")))},
                                                      {"removed", u16(std::to_string(jint(p, "removed")))}}),
         Paint::text, "knowledge-change-passages");
    text(*box, jbool(f, "counted") ? shell_.t("knowledge.change_facts", {{"unsupported", u16(std::to_string(jint(f, "unsupported")))},
                                                                         {"weakened", u16(std::to_string(jint(f, "weakened")))}})
                                   : shell_.t("knowledge.change_counting"),
         Paint::text, "knowledge-change-facts");
    if (!detail_.value("pending", json::array()).empty())
        text(*box, shell_.t("knowledge.change_pending"), Paint::text_secondary, "knowledge-change-pending");
    if (const long long item = jint(detail_, "item_id")) {
        auto* b = button(*box, "knowledge-change-open-item", shell_.t("knowledge.open_item"), [this, item] {
            push_place();
            cited_ = nullptr;
            open_item(item, selected_);
        }, ui::Button::Kind::subtle);
        b->role = ui::Role::link;
        b->enabled = true;
    }
    auto* fl = box->emplace<Node>("knowledge-change-facts-list");
    fl->role = ui::Role::list;
    fl->name = shell_.t("knowledge.facts");
    fl->gap = 2;
    const json entries = detail_.value("entries", json::array());
    for (const auto& e : entries) {
        const long long fid = jint(e, "fact_id");
        const std::string id = "knowledge-change-fact-" + std::to_string(fid);
        const std::u16string effect = shell_.t("knowledge.effect." + jstr(e, "effect"));
        if (jbool(e, "withheld")) {
            text(*fl, shell_.t("knowledge.withheld") + u" · " + effect, Paint::text_secondary, id);
            continue;
        }
        auto* b = button(*fl, id, relation_text(e.value("fact", json::object())) + u" · " + effect, [this, fid] {
            push_place();
            open_fact(fid);
        }, ui::Button::Kind::subtle);
        b->role = ui::Role::link;
        b->enabled = true;
    }
    if (const long long listed = jint(detail_, "listed"); listed > static_cast<long long>(entries.size()))
        text(*box, shell_.t("knowledge.change_more", {{"n", u16(std::to_string(listed))}}), Paint::text_secondary, "knowledge-change-more");
}


// Knowledge (design D5): the categories with All knowledge, Uncategorized and Entities; a category lists its current
// facts, newest first, in pages. Each fact opens its evidence.
void KnowledgeView::build_knowledge_list() {
    ui::Ui& u = shell_.ui();
    const auto top = [this] {
        history_.clear();
        cited_ = nullptr;
    };
    const auto scope_name = [this](const std::string& scope) -> std::u16string {
        if (scope == "all") return shell_.t("knowledge.all_knowledge");
        if (scope == "entities") return shell_.t("knowledge.entities");
        if (scope == "low") return shell_.t("knowledge.low_importance");
        const long long id = std::atoll(scope.c_str() + 1);
        if (const json* cats = jobj(categories_, "categories"))
            for (const auto& c : *cats)
                if (jint(c, "id") == id) return id == 0 ? shell_.t("knowledge.uncategorized") : u16(jstr(c, "name"));
        return std::u16string();
    };
    const auto set_scope = [this](const std::string& scope) {
        knowledge_scope_ = scope;
        facts_ = nullptr;
        entities_ = nullptr;
        load_section();
        rebuild();
    };
    if (knowledge_scope_.empty()) {
        list_->name = shell_.t("knowledge.categories");
        const json* cats = jarr(categories_, "categories");
        if (!cats) {
            text(*list_, shell_.t("common.loading"), Paint::text_secondary);
            return;
        }
        const auto row = [&](const std::string& scope, const std::u16string& title, const std::u16string& meta) {
            auto* r = list_->add(std::make_unique<Row>(u, "knowledge-category-row-" + scope.substr(scope[0] == 'c' ? 1 : 0), title + u", " + meta,
                                                       false, [set_scope, scope] { set_scope(scope); }));
            r->emplace<ui::Label>(u, title, TextStyle::body, Paint::text, false)->role = ui::Role::none;
            r->emplace<ui::Label>(u, meta, TextStyle::caption, Paint::text_secondary, true)->role = ui::Role::none;
        };
        if (cats->size() > 1)  // more than Uncategorized
            button(*list_, "knowledge-publish", shell_.t("knowledge.publish.open") + u"…", [this] { start_publish(0); }, ui::Button::Kind::subtle);
        row("all", shell_.t("knowledge.all_knowledge"), shell_.t("knowledge.all_knowledge_meta"));
        for (const auto& c : *cats) {
            const long long id = jint(c, "id");
            if (id == 0) continue;
            row("c" + std::to_string(id), u16(jstr(c, "name")), shell_.t("knowledge.category_meta"));
        }
        row("c0", shell_.t("knowledge.uncategorized"), shell_.t("knowledge.uncategorized_meta"));
        row("entities", shell_.t("knowledge.entities"), shell_.t("knowledge.entities_meta"));
        // Facts left out of current answers as low importance, where the user can restore or forget them (design D6, D7).
        row("low", shell_.t("knowledge.low_importance"), shell_.t("knowledge.low_importance_meta"));
        return;
    }
    auto* head = row_box(*list_head_, "knowledge-scope-head");
    auto* up = button(*head, "knowledge-scope-up", shell_.t("knowledge.all_categories"), [set_scope] { set_scope(""); }, ui::Button::Kind::subtle,
                      ui::icon::back);
    up->role = ui::Role::link;
    up->enabled = true;
    auto* h = head->emplace<ui::Label>(u, scope_name(knowledge_scope_), TextStyle::body_strong, Paint::text, true, "knowledge-scope-title");
    h->role = ui::Role::heading;
    h->padding.top = 6;
    list_->name = scope_name(knowledge_scope_);
    if (knowledge_scope_.size() > 1 && knowledge_scope_[0] == 'c' && knowledge_scope_ != "c0") {
        const long long category = std::atoll(knowledge_scope_.c_str() + 1);
        button(*head, "knowledge-publish-category", shell_.t("knowledge.publish.open") + u"…", [this, category] { start_publish(category); },
               ui::Button::Kind::subtle)->name = shell_.t("knowledge.publish.open_named", {{"name", scope_name(knowledge_scope_)}});
    }

    if (knowledge_scope_ == "entities") {
        const json* list = jarr(entities_, "entities");
        if (!list) {
            text(*list_, shell_.t("common.loading"), Paint::text_secondary);
            return;
        }
        if (list->empty()) text(*list_, shell_.t("knowledge.no_entities_yet"), Paint::text_secondary, "knowledge-no-entities-list");
        for (const auto& e : *list) {
            const long long eid = jint(e, "id");
            const std::string key = "e" + std::to_string(eid);
            const std::u16string ename = u16(jstr(e, "name")), type = u16(jstr(e, "type"));
            auto* row = list_->add(std::make_unique<Row>(u, "knowledge-entities-row-" + std::to_string(eid), ename + u" (" + type + u")",
                                                         reader_mode_ == Reader::entity && selected_ == key, [this, eid, key, top] {
                                                             top();
                                                             selected_ = key;
                                                             open_entity(eid);
                                                         }));
            row->emplace<ui::Label>(u, ename, TextStyle::body, Paint::text, false)->role = ui::Role::none;
            row->emplace<ui::Label>(u, type, TextStyle::caption, Paint::text_secondary, false)->role = ui::Role::none;
        }
        more_button(entities_);
        return;
    }
    const json* list = jarr(facts_, "facts");
    if (!list) {
        text(*list_, shell_.t("common.loading"), Paint::text_secondary);
        return;
    }
    if (list->empty()) text(*list_, shell_.t("knowledge.no_facts_here"), Paint::text_secondary, "knowledge-no-facts-list");
    for (const auto& f : *list) {
        const long long fid = jint(f, "fact_id");
        const std::string key = "f" + std::to_string(fid);
        const std::u16string title = relation_text(f);
        std::u16string meta = shell_.t("knowledge.fact_state." + jstr(f, "state"));
        if (const std::string st = jstr(f, "standing"); (st == "weak" || st == "set_aside") && u.strings.has("knowledge.standing." + st))
            meta += u" · " + shell_.t("knowledge.standing." + st);
        if (const json cats = f.value("categories", json::array()); !cats.empty()) meta += u" · " + joined(cats);
        auto* row = list_->add(std::make_unique<Row>(u, "knowledge-facts-row-" + std::to_string(fid), title + u" · " + meta,
                                                     reader_mode_ == Reader::fact && selected_ == key, [this, fid, key, top] {
                                                         top();
                                                         selected_ = key;
                                                         open_fact(fid);
                                                     }));
        row->emplace<ui::Label>(u, title, TextStyle::body, Paint::text, true)->role = ui::Role::none;
        row->emplace<ui::Label>(u, meta, TextStyle::caption, Paint::text_secondary, true)->role = ui::Role::none;
    }
    more_button(facts_);
}

// Review (design D5): possible inconsistencies, changed evidence (Source change reports) and suggested categories,
// chosen by reason; each list in pages.
void KnowledgeView::build_review_list() {
    ui::Ui& u = shell_.ui();
    const auto top = [this] {
        history_.clear();
        cited_ = nullptr;
    };
    auto* kinds = row_box(*list_head_, "knowledge-review-kinds");
    kinds->role = ui::Role::group;
    kinds->name = shell_.t("knowledge.review_kinds");
    kinds->gap = 4;
    for (const char* k : {"inconsistencies", "changes", "categories"}) {
        const std::string kind = k;
        list_chip(*kinds, "knowledge-review-kind-" + kind, shell_.t("knowledge.review_kind." + kind), kind == review_kind_, [this, kind] {
            if (kind == review_kind_) return;
            review_kind_ = kind;
            load_section();
            rebuild();
        });
    }
    list_->name = shell_.t("knowledge.review_kind." + review_kind_);
    const auto loading = [&] { text(*list_, shell_.t("common.loading"), Paint::text_secondary); };

    if (review_kind_ == "changes") {
        const json* list = jarr(review_changes_, "items");
        if (!list) return loading();
        if (list->empty()) text(*list_, shell_.t("knowledge.no_changes"), Paint::text_secondary, "knowledge-no-review-changes");
        for (const auto& r : *list) {
            const long long rid = jint(r, "id");
            const std::string key = "c" + std::to_string(rid);
            const json p = r.value("passages", json::object()), f = r.value("facts", json::object());
            const std::u16string title = shell_.t("knowledge.change_title", {{"title", u16(jstr(r, "title"))},
                                                                             {"revision", u16(std::to_string(jint(r, "revision")))}});
            const std::u16string meta = jbool(f, "counted") ? shell_.t("knowledge.change_lost", {{"n", u16(std::to_string(jint(f, "lost_support")))}})
                                                            : shell_.t("knowledge.change_counting");
            auto* row = list_->add(std::make_unique<Row>(u, "knowledge-review-change-" + std::to_string(rid), title + u" · " + meta,
                                                         reader_mode_ == Reader::change && selected_ == key, [this, rid, key, top] {
                                                             top();
                                                             selected_ = key;
                                                             open_change(rid);
                                                         }));
            row->emplace<ui::Label>(u, title, TextStyle::body, Paint::text, true)->role = ui::Role::none;
            row->emplace<ui::Label>(u, meta, TextStyle::caption, Paint::text_secondary, true)->role = ui::Role::none;
        }
        more_button(review_changes_);
        return;
    }
    if (review_kind_ == "categories") {
        const json* list = jarr(suggestions_, "items");
        if (!list) return loading();
        build_category_names();
        const json* names = jobj(category_names_, "items");
        if (list->empty() && (!names || names->empty()))
            text(*list_, shell_.t("knowledge.no_suggestions"), Paint::text_secondary, "knowledge-no-suggestions");
        for (const auto& s : *list) {
            const long long fid = jint(s, "fact_id"), cid = jint(s, "category_id");
            const std::string key = "f" + std::to_string(fid);
            const std::u16string title = relation_text(s.value("fact", json::object()));
            const std::u16string meta = shell_.t("knowledge.suggested", {{"name", u16(jstr(s, "name"))}, {"reason", u16(jstr(s, "reason"))}});
            auto* row = list_->add(std::make_unique<Row>(u, "knowledge-suggestion-" + std::to_string(fid) + "-" + std::to_string(cid),
                                                         title + u" · " + meta, reader_mode_ == Reader::fact && selected_ == key,
                                                         [this, fid, key, top] {
                                                             top();
                                                             selected_ = key;
                                                             open_fact(fid);
                                                         }));
            row->emplace<ui::Label>(u, title, TextStyle::body, Paint::text, true)->role = ui::Role::none;
            row->emplace<ui::Label>(u, meta, TextStyle::caption, Paint::text_secondary, true)->role = ui::Role::none;
        }
        more_button(suggestions_);
        return;
    }
    const json* list = jarr(reviews_, "items");
    if (!list) return loading();
    if (const json* c = jobj(reviews_, "consistency"); c && !jbool(*c, "active"))
        text(*list_, shell_.t("knowledge.consistency_off"), Paint::text_secondary, "knowledge-consistency-off");
    else if (c && jint(*c, "pending") > 0)
        text(*list_, shell_.t("knowledge.consistency_pending", {{"n", u16(std::to_string(jint(*c, "pending")))}}), Paint::text_secondary,
             "knowledge-consistency-pending");
    if (list->empty()) text(*list_, shell_.t("knowledge.no_reviews"), Paint::text_secondary, "knowledge-no-reviews");
    for (const auto& r : *list) {
        const long long rid = jint(r, "review_id");
        const std::string key = "r" + std::to_string(rid);
        const std::u16string title = relation_text(r["left"]) + u" ↔ " + relation_text(r["right"]);
        const std::u16string state = shell_.t("knowledge.review_state." + jstr(r, "state"));
        auto* row = list_->add(std::make_unique<Row>(u, "knowledge-review-row-" + std::to_string(rid), title + u" · " + state,
                                                     reader_mode_ == Reader::review && selected_ == key, [this, rid, key, top] {
                                                         top();
                                                         selected_ = key;
                                                         open_review(rid);
                                                     }));
        row->emplace<ui::Label>(u, title, TextStyle::body, Paint::text, true)->role = ui::Role::none;
        row->emplace<ui::Label>(u, state, TextStyle::caption, Paint::text_secondary, false)->role = ui::Role::none;
    }
    more_button(reviews_);
}

// Suggested new category names (Inspectable Category Assignment): each lists the facts it would hold with the words
// it rests on, and places none of them until it is accepted; it can be renamed or dismissed instead.
void KnowledgeView::build_category_names() {
    const json* names = jobj(category_names_, "items");
    if (!names || names->empty()) return;
    ui::Ui& u = shell_.ui();
    const auto top = [this] {
        history_.clear();
        cited_ = nullptr;
    };
    const auto changed = [this](const json&) { load_section(); };
    list_->emplace<ui::Label>(u, shell_.t("knowledge.new_categories"), TextStyle::body_strong)->role = ui::Role::heading;
    for (const auto& n : *names) {
        const long long nid = jint(n, "id");
        const std::string sid = std::to_string(nid);
        const std::u16string cname = u16(jstr(n, "name"));
        const json facts = n.value("facts", json::array());
        auto* group = list_->emplace<Node>("knowledge-category-name-" + sid);
        group->role = ui::Role::group;
        group->name = shell_.t("knowledge.new_category_named", {{"name", cname}});
        group->gap = 2;
        group->emplace<ui::Label>(u, cname, TextStyle::body, Paint::text, true)->role = ui::Role::none;
        group->emplace<ui::Label>(u, shell_.t("knowledge.new_category_meta", {{"reason", u16(jstr(n, "reason"))},
                                                                             {"n", u16(std::to_string(facts.size()))}}),
                                  TextStyle::caption, Paint::text_secondary, true)->role = ui::Role::none;
        for (const auto& f : facts) {
            const long long fid = jint(f, "fact_id");
            const std::string key = "f" + std::to_string(fid);
            const std::u16string title = relation_text(f.value("fact", json::object()));
            const std::u16string quote = u16(jstr(f, "excerpt"));
            auto* row = group->add(std::make_unique<Row>(u, "knowledge-category-name-fact-" + sid + "-" + std::to_string(fid),
                                                         title + u" · " + quote, reader_mode_ == Reader::fact && selected_ == key,
                                                         [this, fid, key, top] {
                                                             top();
                                                             selected_ = key;
                                                             open_fact(fid);
                                                         }));
            row->emplace<ui::Label>(u, title, TextStyle::body, Paint::text, true)->role = ui::Role::none;
            row->emplace<ui::Label>(u, quote, TextStyle::caption, Paint::text_secondary, true)->role = ui::Role::none;
        }
        auto* actions = row_box(*group, "knowledge-category-name-actions-" + sid);
        actions->gap = 4;
        button(*actions, "knowledge-category-name-accept-" + sid, shell_.t("knowledge.new_category_accept"), [this, nid, changed] {
            act(methods::knowledge_category_name_accept, {{"id", nid}}, changed);
        }, ui::Button::Kind::subtle)->name = shell_.t("knowledge.new_category_accept_named", {{"name", cname}});
        button(*actions, "knowledge-category-name-rename-" + sid, shell_.t("knowledge.new_category_rename"), [this, nid, cname, changed] {
            shell_.ask_text_value("knowledge-category-name-dialog", shell_.t("knowledge.new_category_rename"), shell_.t("knowledge.category_name"),
                                  cname, [this, nid, changed](const std::string& renamed) {
                                      act(methods::knowledge_category_name_rename, {{"id", nid}, {"name", renamed}}, changed);
                                  });
        }, ui::Button::Kind::subtle)->name = shell_.t("knowledge.new_category_rename_named", {{"name", cname}});
        button(*actions, "knowledge-category-name-dismiss-" + sid, shell_.t("knowledge.new_category_dismiss"), [this, nid, changed] {
            act(methods::knowledge_category_name_dismiss, {{"id", nid}}, changed);
        }, ui::Button::Kind::subtle)->name = shell_.t("knowledge.new_category_dismiss_named", {{"name", cname}});
    }
}

void KnowledgeView::load_fact_categories(long long fact_id) {
    std::weak_ptr<int> alive = alive_;
    if (!categories_.is_object())  // the categories to put the fact in
        shell_.call(methods::knowledge_categories, json::object(), [this, alive](Result<json> r) {
            if (!alive.lock() || !r) return;
            categories_ = *r;
            rebuild();
        });
    shell_.call(methods::knowledge_fact_categories, {{"fact_id", fact_id}}, [this, alive, fact_id](Result<json> r) {
        if (!alive.lock() || reader_mode_ != Reader::fact || detail_id_ != fact_id) return;
        fact_categories_ = r ? *r : json{{"fact_id", fact_id}, {"assignments", json::array()}};
        rebuild();
    });
}

// The fact's categories with why each is there (Inspectable Category Assignment): a suggestion is kept or rejected,
// a choice of the user's can be undone, and the fact can be put in another category.
void KnowledgeView::build_fact_categories(Node& parent, long long fact_id) {
    if (!fact_categories_.is_object() || jint(fact_categories_, "fact_id") != fact_id) return;
    ui::Ui& u = shell_.ui();
    parent.emplace<ui::Label>(u, shell_.t("knowledge.categories"), TextStyle::body_strong)->role = ui::Role::heading;
    auto* list = parent.emplace<Node>("knowledge-fact-category-list");
    list->role = ui::Role::list;
    list->name = shell_.t("knowledge.categories");
    list->gap = 2;
    const json assignments = fact_categories_.value("assignments", json::array());
    std::set<long long> assigned;
    const auto changed_categories = [this, fact_id](const json&) {
        open_fact(fact_id);
        if (section_ == "review" || section_ == "knowledge") load_section();
    };
    for (const auto& a : assignments) {
        const long long cid = jint(a, "category_id");
        const std::string sid = std::to_string(cid), decision = jstr(a, "decision");
        const std::u16string cname = u16(jstr(a, "name"));
        assigned.insert(cid);
        std::u16string why = decision == "automatic" ? shell_.t("knowledge.category_suggested", {{"reason", u16(jstr(a, "reason"))}})
                             : decision == "manual"  ? shell_.t("knowledge.category_manual")
                                                     : shell_.t("knowledge.category_rejected");
        auto* line = row_box(*list, "knowledge-fact-category-" + sid);
        line->role = ui::Role::list_item;
        line->name = cname + u", " + why;
        auto* names = line->emplace<Node>();
        names->gap = 2;
        names->width = Sizing::fill;
        names->emplace<ui::Label>(u, cname, TextStyle::body, Paint::text, true)->role = ui::Role::none;
        names->emplace<ui::Label>(u, why, TextStyle::caption, Paint::text_secondary, true)->role = ui::Role::none;
        if (const std::string excerpt = jstr(a, "excerpt"); !excerpt.empty())
            names->emplace<ui::Label>(u, u16(excerpt), TextStyle::caption, Paint::text_secondary, true)->role = ui::Role::none;
        const auto decide = [this, fact_id, cid, changed_categories](const std::string& d) {
            act(methods::knowledge_category_decide, {{"fact_id", fact_id}, {"category_id", cid}, {"decision", d}}, changed_categories);
        };
        if (decision == "automatic") {
            button(*line, "knowledge-fact-category-keep-" + sid, shell_.t("knowledge.category_keep"), [decide] { decide("manual"); },
                   ui::Button::Kind::subtle)->name = shell_.t("knowledge.category_keep_named", {{"name", cname}});
            button(*line, "knowledge-fact-category-reject-" + sid, shell_.t("knowledge.category_reject"), [decide] { decide("rejected"); },
                   ui::Button::Kind::subtle)->name = shell_.t("knowledge.category_reject_named", {{"name", cname}});
        } else {
            button(*line, "knowledge-fact-category-reset-" + sid, shell_.t("knowledge.category_reset"), [this, fact_id, cid, changed_categories] {
                act(methods::knowledge_category_reset, {{"fact_id", fact_id}, {"category_id", cid}}, changed_categories);
            }, ui::Button::Kind::subtle)->name = shell_.t("knowledge.category_reset_named", {{"name", cname}});
        }
    }
    if (assignments.empty()) text(*list, shell_.t("knowledge.uncategorized"), Paint::text_secondary, "knowledge-fact-uncategorized");
    // Put the fact in another category: a menu of the categories it is not in.
    std::vector<std::pair<long long, std::u16string>> others;
    if (const json* cats = jobj(categories_, "categories"))
        for (const auto& c : *cats)
            if (const long long id = jint(c, "id"); id && !assigned.count(id)) others.emplace_back(id, u16(jstr(c, "name")));
    if (others.empty()) return;
    auto* add_button = button(parent, "knowledge-fact-category-add", shell_.t("knowledge.category_add"), nullptr, ui::Button::Kind::subtle,
                              ui::icon::add);
    add_button->on_click = [this, add_button, others, fact_id, changed_categories] {
        auto m = std::make_unique<ui::Menu>("knowledge-fact-category-menu", shell_.t("knowledge.category_add"));
        for (const auto& [id, cat] : others) {
            const long long cid = id;
            m->add_item(shell_.ui(), "knowledge-fact-category-choose-" + std::to_string(cid), cat, [this, fact_id, cid, changed_categories] {
                act(methods::knowledge_category_decide, {{"fact_id", fact_id}, {"category_id", cid}, {"decision", "manual"}}, changed_categories);
            });
        }
        shell_.window().overlay().show(std::move(m), add_button->frame(), true);
    };
}

}  // namespace wb::shell
