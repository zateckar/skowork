// Small element helpers the views share: a body-text label, a fitted button and the menu of a choice button.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/json.h"
#include "ui/elements.h"
#include "ui/window.h"

namespace wb::shell {

class Shell;

// Mail Check above a message (client/work-inbox Mail Check On The Approval Card): the findings as sentences, why an
// unattended mail waits, and the sources with their Standing. `editing`: the text may differ from the one compared.
void build_mail_check(Shell& shell, ui::Node& parent, const std::string& id, const json& check, bool editing);

// A wrapping label in body text.
inline ui::Label* add_text(ui::Node& parent, ui::Ui& u, const std::u16string& s, ui::Paint color = ui::Paint::text,
                           const std::string& id = {}) {
    return parent.emplace<ui::Label>(u, s, ui::TextStyle::body, color, true, id);
}

// A button as wide as its label, running `f` when clicked.
inline ui::Button* add_button(ui::Node& parent, ui::Ui& u, const std::string& id, const std::u16string& label,
                              std::function<void()> f, ui::Button::Kind kind = ui::Button::Kind::standard,
                              char16_t glyph = 0) {
    auto* b = parent.emplace<ui::Button>(u, id, label, kind, glyph);
    b->width = ui::Sizing::fit;
    b->on_click = std::move(f);
    return b;
}

// The options of a choice button as a menu under it (<id>-menu, items <id>-<value>); `pick` gets the chosen value.
inline void show_choice_menu(ui::Window& window, ui::Button* anchor, const std::string& id,
                             const std::vector<std::pair<std::string, std::u16string>>& options,
                             std::function<void(const std::string&)> pick) {
    auto m = std::make_unique<ui::Menu>(id + "-menu", anchor->name);
    for (const auto& [value, text] : options) m->add_item(window.ui(), id + "-" + value, text, [pick, value] { pick(value); });
    window.overlay().show(std::move(m), anchor->frame(), true);
    window.render();
}

}  // namespace wb::shell
