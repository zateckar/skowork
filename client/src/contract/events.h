// The names the host and the window share (restructure-client-composition D1). This file is the one place a name is
// written: host registration, window calls, window events and control-channel pushes use these constants, so a wrong
// name does not compile. Keep each list sorted; tests check uniqueness and the naming pattern.
// Events the host sends to the window (client/work-inbox Live Feed Updates and the pages that refresh on them).
#pragma once

#include "contract/names.h"

#define SKOWORK_WINDOW_EVENTS(X) \
    X(agenda_changed, "agenda.changed") \
    X(apps_changed, "apps.changed") \
    X(automations_changed, "automations.changed") \
    X(daily_report_changed, "daily_report.changed") \
    X(dictation_changed, "dictation.changed") \
    X(inbox_changed, "inbox.changed") \
    X(knowledge_changed, "knowledge.changed") \
    X(mail_changed, "mail.changed") \
    X(meetings_changed, "meetings.changed") \
    X(messaging_changed, "messaging.changed") \
    X(run_event, "run.event") \
    X(speech_changed, "speech.changed") \
    X(status, "status") \
    X(teams_changed, "teams.changed") \
    X(triage_changed, "triage.changed")

namespace wb::contract::events {

#define SKOWORK_CONTRACT_CONSTANT(id, text) inline constexpr WindowEvent id = detail::Factory::make<WindowEventKind>(text);
SKOWORK_WINDOW_EVENTS(SKOWORK_CONTRACT_CONSTANT)
#undef SKOWORK_CONTRACT_CONSTANT

#define SKOWORK_CONTRACT_ENTRY(id, text) id,
inline constexpr std::array all{SKOWORK_WINDOW_EVENTS(SKOWORK_CONTRACT_ENTRY)};
#undef SKOWORK_CONTRACT_ENTRY

}  // namespace wb::contract::events
