// The events capabilities publish on the host's EventBus (restructure-client-composition D2). Each names the thread it
// is published on: a handler of an event published "on the background pool" may work there; every other handler posts
// work that takes time.
#pragma once

#include "base/json.h"
#include "contract/events.h"
#include "mail/mail_service.h"
#include "meeting/meeting_service.h"
#include "policy/core.h"
#include "teams/teams_service.h"

#include <memory>
#include <string>

namespace wb::events {

// An event for the window. The window module sends it on, on the main thread and only while the window is open. Any thread.
struct WindowNotice {
    contract::WindowEvent event;
    json data;
};
// app.status changed outside the once-a-second check. Any thread.
struct StatusChanged {};

// The control channel (its threads).
struct ConnectionChanged { bool up = false; };
struct AccessRevoked {};   // the installation was revoked
struct AccessRestored {};  // re-registered after it was locked

// The Policy bundle in force changed; null: none is valid. The thread that applied it.
struct PolicyChanged { std::shared_ptr<const policy::EffectivePolicy> policy; };

// Skills on disk changed; `name`: only this Skill (empty: any). Any thread.
struct SkillsChanged { std::string name; };

// A Run event as JSON ({kind, run_id, thread_id, seq, at, data}), on the runtime thread that emitted it.
struct RunEventEmitted { const json& event; };
// A Run in the Thread reached its end. The same thread, after RunEventEmitted.
struct ThreadFinished { std::string thread_id; };

// Mail and calendar.
struct MailEventSeen { const mail::MailEvent& event; };                  // the mail sync thread
struct MailSent { std::string conversation; long long sent_at = 0; };    // on the background pool
struct MailChanged {};       // connection, settings or exclusions changed; on the background pool
struct MailAvailability {};  // the mailbox may have become available or not; on the background pool

struct TeamsEventSeen { const teams::TeamsEvent& event; };  // on the background pool

struct ChatMessageReceived { const json& payload; };  // a pushed Chat message; on the background pool

// Meetings (the meeting service's threads).
struct MeetingTranscribed { const meeting::MeetingRecord& meeting; const json& turns; };
struct MeetingRemoved { std::string id; };
struct MeetingEvent { std::string event; const json& meeting; };  // for meeting Triggers
struct MeetingAvailability { bool available = false; };  // also on the thread that applied a policy change

struct SessionUnlocked {};  // the main thread

}  // namespace wb::events
