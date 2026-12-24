#include "app/modules/modules.h"

namespace wb {

void add_modules(ModuleHost& modules, ModuleContext& host) {
    modules.add(make_host_module(host));
    modules.add(make_storage_module(host));
    modules.add(make_telemetry_module(host));
    modules.add(make_workers_module(host));
    modules.add(make_window_module(host));
    modules.add(make_identity_module(host));
    modules.add(make_decision_log_module(host));
    modules.add(make_policy_module(host));
    modules.add(make_model_module(host));
    modules.add(make_skills_module(host));
    modules.add(make_agent_module(host));
    modules.add(make_browser_module(host));
    modules.add(make_computer_module(host));
    modules.add(make_tools_module(host));
    modules.add(make_mcp_module(host));
    modules.add(make_apps_module(host));
    modules.add(make_inbox_module(host));
    modules.add(make_skill_authoring_module(host));
    modules.add(make_runs_module(host));
    modules.add(make_scheduler_module(host));
    modules.add(make_mail_module(host));
    modules.add(make_triage_module(host));
    modules.add(make_teams_module(host));
    modules.add(make_knowledge_module(host));
    modules.add(make_meetings_module(host));
    modules.add(make_dictation_module(host));
    modules.add(make_messaging_module(host));
    modules.add(make_agenda_module(host));
    modules.add(make_report_module(host));
    modules.add(make_evaluation_module(host));
}

}  // namespace wb
