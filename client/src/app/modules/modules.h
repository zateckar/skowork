// The host's capability modules (restructure-client-composition D3): one file each in this folder. add_modules lists
// them in start order; every module comes after the ones it needs.
#pragma once

#include "app/module_context.h"

#include <memory>

namespace wb {

namespace module_names {
inline constexpr std::string_view host = "host", storage = "storage", telemetry = "telemetry", workers = "workers",
                                  window = "window", identity = "identity", decision_log = "decision-log", policy = "policy",
                                  model = "model", skills = "skills", agent = "agent", browser = "browser",
                                  computer = "computer", tools = "tools", mcp = "mcp", apps = "apps", inbox = "inbox",
                                  skill_authoring = "skill-authoring", runs = "runs", scheduler = "scheduler", mail = "mail",
                                  triage = "triage", teams = "teams", knowledge = "knowledge", meetings = "meetings",
                                  dictation = "dictation", messaging = "messaging", agenda = "agenda", report = "report",
                                  evaluation = "evaluation";
}  // namespace module_names

std::unique_ptr<CapabilityModule> make_host_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_storage_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_telemetry_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_workers_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_window_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_identity_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_policy_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_decision_log_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_model_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_skills_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_agent_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_browser_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_computer_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_tools_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_mcp_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_apps_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_inbox_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_skill_authoring_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_runs_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_scheduler_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_mail_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_triage_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_teams_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_knowledge_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_meetings_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_dictation_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_messaging_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_agenda_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_report_module(ModuleContext& host);
std::unique_ptr<CapabilityModule> make_evaluation_module(ModuleContext& host);

// Adds every module in start order.
void add_modules(ModuleHost& modules, ModuleContext& host);

}  // namespace wb
