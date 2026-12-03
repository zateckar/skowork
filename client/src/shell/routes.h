// Routes of the window (client/work-inbox), the same strings the web UI used as hashes, so tray menu items, toasts
// and the skowork:// handler keep opening the same places:
//   #/inbox, #/inbox/<view>, #/inbox/folder/<id>, #/threads/new, #/threads/<id>[?msg=<run>:<seq>],
//   #/status, #/settings, #/settings/<section> (Settings Navigation), #/settings/telemetry, #/about,
//   #/skills/new[?thread=<id>] (the Skill editor, with a draft from a Thread), #/skills/edit/<name>,
//   #/automations/<id> (a Trigger and its history), #/automations/new, #/automations/edit/<id>,
//   #/knowledge (the Knowledge view, add-knowledge-sharing design D4), #/apps (the Apps view, add-local-apps),
//   #/agenda, #/calendar (the Calendar page, add-local-outlook-and-teams),
//   #/chats (the Inbox list of Chats, with the directory in the reading pane), #/chats/<id> (a Chat in the reading pane;
//   add-chats-in-inbox design D3, D4)
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "shell/inbox_model.h"

namespace wb::shell {

enum class RouteName { inbox, thread, new_thread, status, settings, telemetry, about, skill_editor, automation, automation_editor, knowledge, apps, chat, agenda, calendar };

// The routes shown in the page pane rather than the Inbox.
inline bool is_page(RouteName n) {
    return n == RouteName::status || n == RouteName::settings || n == RouteName::telemetry || n == RouteName::about ||
           n == RouteName::skill_editor || n == RouteName::automation || n == RouteName::automation_editor ||
           n == RouteName::knowledge || n == RouteName::apps || n == RouteName::agenda || n == RouteName::calendar;
}

struct MessageRef {
    std::string run_id;
    long long seq = 0;
    bool operator==(const MessageRef&) const = default;
};

struct Route {
    RouteName name = RouteName::inbox;
    std::string hash = "#/inbox";  // canonical
    ViewId view = "inbox";         // inbox routes
    std::string thread_id;         // thread routes; the Thread a Skill draft comes from; the Chat of a chat route
    std::string skill;             // the private Skill the editor opens (empty: a new one)
    std::string trigger;           // the Trigger shown or edited (empty: a new one)
    std::string section;           // the Settings section of #/settings/<section> (empty: the one chosen last); the
                                   // Agenda item of #/agenda/<item id>
    std::optional<MessageRef> msg;
};

inline const char* const kSmartViews[] = {"unread", "action", "running", "all", "archive"};

std::string view_hash(const ViewId& view);
std::string thread_hash(const std::string& thread_id, const std::optional<MessageRef>& msg = std::nullopt);
// The hashes of the other places the views open, in the formats listed above.
std::string new_thread_hash();                                 // #/threads/new
std::string chat_hash(const std::string& chat_id);             // #/chats/<id>
std::string settings_hash(const std::string& section = {});    // #/settings, #/settings/<section>
std::string skill_edit_hash(const std::string& name);          // #/skills/edit/<name>
std::string new_skill_hash(const std::string& thread_id = {}); // #/skills/new[?thread=<id>]
std::string automation_hash(const std::string& id);            // #/automations/<id>
std::string automation_edit_hash(const std::string& id);       // #/automations/edit/<id>
std::string new_automation_hash();                             // #/automations/new
// A page without parameters: #/status, #/about, #/knowledge, #/apps, #/agenda, #/calendar; #/inbox for any other.
std::string page_hash(RouteName page);
// Accepts "#/about", "/about", "about", with an optional query string or trailing slash; nullopt if unknown.
std::optional<Route> parse_route(std::string_view input);
Route default_route();

}  // namespace wb::shell
