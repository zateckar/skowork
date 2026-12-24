// What the Daily report is built from (client/daily-report design D7): only the local copies, never excluded or
// withheld items, never the user's own messages. The app supplies the sources as plain records; the choice of what goes
// into the digest is made here. Portable, no I/O; times are shown in local time.
#pragma once

#include "report/report_core.h"

#include <functional>
#include <string>
#include <vector>

namespace wb::report {

struct CollectEvent {
    std::string id, subject, location, organizer_name, organizer_address;
    long long start_at = 0, end_at = 0;
    bool cancelled = false, withheld = false, masked = false, online = false, all_day = false;
};
struct CollectMail {
    std::string id, subject, from_name, from_address, body, preview;
    std::vector<std::string> to;  // the To addresses
    long long received_at = 0;
    bool is_read = false, has_attachments = false, withheld = false, is_draft = false;
    bool own_folder = false;  // in one of the user's own folders (sent items, drafts, outbox)
    std::string origin = {};       // the knowledge origin of the author
};
struct CollectChat {
    std::string conversation_id, message_id, conversation, conversation_type, sender, text;
    long long at_ms = 0;
    bool mentions_me = false;
    std::string origin = {};
};

// A day's bounds and the end of "due within two working days" (local time): until the end of the second working day
// after today, by the report's working days.
struct DayWindow {
    long long day_start = 0, day_end = 0, soon_until = 0;
};
DayWindow day_window(long long now_ms, const Settings& settings);
// "YYYY-MM-DD HH:MM" in local time.
std::string local_minute(long long ms);

struct CollectSources {
    std::string user_address;  // the signed-in mail account; the user's own mail is left out
    Settings settings;         // the working days
    // Each source is optional: empty when it is unavailable or turned off.
    std::function<std::vector<CollectEvent>(long long from_ms, long long to_ms)> events;
    std::function<std::vector<CollectMail>(long long since_ms)> mail;  // newest first
    // Teams messages relevant to the user since `since_ms`, none before `floor_ms`, newest first.
    std::function<std::vector<CollectChat>(long long since_ms, long long floor_ms, size_t limit)> chats;
    std::function<json()> agenda;           // the Agenda's list ({"items": [...]})
    std::function<TriageDigest()> triage;   // information items since the last report and the open action items
};

Digest collect_digest(const CollectSources& sources, long long since_ms, long long now_ms);

}  // namespace wb::report
