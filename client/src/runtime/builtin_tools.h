// The runtime's own tools (client/agent-runtime): their ids and their recovery facts (improve-proactive-durable-work
// design D3). The runtime declares these facts on the built-in ToolDefs; the run store reads them for calls recorded
// before the operation ledger existed, when no ToolDef is at hand. This header is their single source.
#pragma once

#include <string_view>

namespace wb::runtime::builtin {

inline constexpr const char* kFindTools = "find_tools";
inline constexpr const char* kAskUser = "ask_user";
inline constexpr const char* kReadAttachment = "read_attachment";
inline constexpr const char* kUpdatePlan = "update_plan";
inline constexpr const char* kDelegate = "delegate";
inline constexpr const char* kUseSkill = "use_skill";

// Discovery, attachment reads, Questions and plan updates have no effect outside the Run: a call without a recorded
// result may simply be made again.
inline bool replay_safe(std::string_view id) {
    return id == kFindTools || id == kReadAttachment || id == kAskUser || id == kUpdatePlan;
}

// delegate and use_skill start Child Runs, whose own calls are in the ledger.
inline bool starts_child_run(std::string_view id) { return id == kDelegate || id == kUseSkill; }

// Every id the runtime reserves for itself.
inline bool reserved(std::string_view id) { return replay_safe(id) || starts_child_run(id); }

}  // namespace wb::runtime::builtin
