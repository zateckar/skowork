// The names the host and the window share (restructure-client-composition D1). This file is the one place a name is
// written: host registration, window calls, window events and control-channel pushes use these constants, so a wrong
// name does not compile. Keep each list sorted; tests check uniqueness and the naming pattern.
// Control-channel push types the client accepts (client/control-channel).
#pragma once

#include "contract/names.h"

#define SKOWORK_PUSH_TYPES(X) \
    X(chat_changed, "chat-changed") \
    X(chat_message, "chat-message") \
    X(minimum_version, "minimum-version") \
    X(policy_changed, "policy-changed") \
    X(presence_changed, "presence-changed") \
    X(remote_task, "remote-task") \
    X(remote_task_cancelled, "remote-task-cancelled") \
    X(remote_task_claimed, "remote-task-claimed") \
    X(revocation, "revocation") \
    X(skill_revoked, "skill-revoked") \
    X(skills_changed, "skills-changed")

namespace wb::contract::push {

#define SKOWORK_CONTRACT_CONSTANT(id, text) inline constexpr PushType id = detail::Factory::make<PushTypeKind>(text);
SKOWORK_PUSH_TYPES(SKOWORK_CONTRACT_CONSTANT)
#undef SKOWORK_CONTRACT_CONSTANT

#define SKOWORK_CONTRACT_ENTRY(id, text) id,
inline constexpr std::array all{SKOWORK_PUSH_TYPES(SKOWORK_CONTRACT_ENTRY)};
#undef SKOWORK_CONTRACT_ENTRY

}  // namespace wb::contract::push
