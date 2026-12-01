#include "ui/generated_citations.h"

#include "ui/text16.h"

namespace wb::ui {

void add_generated_citations(Ui& ui, Node& parent, const json& citations, const GeneratedCitationResolver& resolve,
                             const std::string& id_prefix) {
    if (!citations.is_array() || citations.empty()) return;
    // One wrapping row of compact links (client/work-inbox Compact Citation Links).
    auto* row = parent.emplace<Box>(id_prefix + "-citations");
    row->axis = Axis::row;
    row->wraps = true;
    row->gap = 4;
    Node& into = *row;
    for (size_t i = 0; i < citations.size(); ++i) {
        if (!citations[i].is_string()) continue;
        const auto id = citations[i].get<std::string>();
        const auto citation = resolve ? resolve(id) : std::nullopt;
        if (citation && citation->open) {
            auto* link = into.emplace<Button>(ui, id_prefix + "-citation-" + std::to_string(i),
                                              u"[" + to_utf16(id) + u"] " + citation->title, Button::Kind::subtle);
            link->make_inline();
            link->role = Role::link;
            link->name = ui.strings.get("generated.citation.open", {{"number", to_utf16(id)}, {"title", citation->title}});
            link->on_click = citation->open;
        } else {
            into.emplace<Label>(ui, ui.strings.get("generated.citation.unverified", {{"number", to_utf16(id)}}),
                                TextStyle::caption, Paint::text_secondary, false, id_prefix + "-unverified-" + std::to_string(i));
        }
    }
}

}  // namespace wb::ui
