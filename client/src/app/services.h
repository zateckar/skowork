// The services that modules share across modules and threads (restructure-client-composition D4). The owning module
// publishes them when it starts and withdraws them in stop() or release() (see HostModule). Readers call get(), check for null and hold the
// result for the length of their call.
#pragma once

#include "app/service_slot.h"

#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>

namespace wb {

class AgentService;
class AppStore;
class AppWindow;
class BrowserLauncher;
class ControlChannel;
class ControlPlaneClient;
class MailTrust;
class SkillAuthoring;
class ToastNotifier;
class TokenManager;
class WorkerHost;
namespace agenda { class Service; }
namespace apps { class AppManager; }
namespace browser { class BrowserService; }
namespace computer { class ComputerService; }
namespace connectors { class ConnectorManager; }
namespace eval { class DecisionLog; class QualityCounters; }
namespace inbox { class InboxService; }
namespace knowledge { class KnowledgeService; }
namespace mail { class MailService; }
namespace mcp { class McpManager; }
namespace meeting { class DictationService; class MeetingService; }
namespace messaging { class MessagingService; }
namespace model { class ModelClient; }
namespace policy { class DecisionLog; class FolderGrants; class PolicyEnforcer; class PolicyManager; }
namespace report { class DailyReport; }
namespace sandbox { class EgressProxy; class Sandbox; }
namespace scheduler { class Scheduler; }
namespace skills { class Catalog; class SkillSync; }
namespace teams { class TeamsService; }
namespace telemetry { class TelemetryService; }
namespace tools { class SeenFiles; }
namespace triage { class TriageService; }
class McpToolDefs;        // app/modules/common.h
class DocumentExtractor;  // app/modules/common.h

struct HostServices {
    ServiceSlot<AppStore> store;
    ServiceSlot<telemetry::TelemetryService> telemetry;
    ServiceSlot<WorkerHost> workers;
    ServiceSlot<AppWindow> window;      // used on the main thread only
    ServiceSlot<ToastNotifier> toasts;  // used on the main thread only
    ServiceSlot<BrowserLauncher> launcher;
    ServiceSlot<TokenManager> tokens;
    ServiceSlot<ControlPlaneClient> control_plane;
    ServiceSlot<ControlChannel> channel;
    ServiceSlot<policy::PolicyManager> policy;
    ServiceSlot<policy::DecisionLog> decisions;
    ServiceSlot<policy::FolderGrants> grants;
    ServiceSlot<policy::PolicyEnforcer> enforcer;
    ServiceSlot<sandbox::EgressProxy> egress_proxy;
    ServiceSlot<sandbox::Sandbox> sandbox;
    ServiceSlot<eval::DecisionLog> user_decisions;  // client/evaluation User Decision Log
    ServiceSlot<eval::QualityCounters> quality;     // client/telemetry Quality Counters
    ServiceSlot<model::ModelClient> model;
    ServiceSlot<skills::SkillSync> skill_sync;
    ServiceSlot<skills::Catalog> skill_catalog;
    ServiceSlot<SkillAuthoring> skill_authoring;
    ServiceSlot<MailTrust> mail_trust;  // what the client knows about the trust of mail (add-knowledge-trust)
    ServiceSlot<AgentService> agent;
    ServiceSlot<DocumentExtractor> extractor;
    ServiceSlot<tools::SeenFiles> seen_files;
    ServiceSlot<mcp::McpManager> mcp;
    ServiceSlot<McpToolDefs> mcp_tools;
    ServiceSlot<connectors::ConnectorManager> connectors;
    ServiceSlot<browser::BrowserService> browser;
    ServiceSlot<computer::ComputerService> computer;
    ServiceSlot<apps::AppManager> apps;
    ServiceSlot<inbox::InboxService> inbox;
    ServiceSlot<scheduler::Scheduler> scheduler;
    ServiceSlot<mail::MailService> mail;
    ServiceSlot<triage::TriageService> triage;
    ServiceSlot<teams::TeamsService> teams;
    ServiceSlot<knowledge::KnowledgeService> knowledge;
    ServiceSlot<meeting::MeetingService> meetings;
    ServiceSlot<meeting::DictationService> dictation;
    ServiceSlot<messaging::MessagingService> messaging;
    ServiceSlot<agenda::Service> agenda;
    ServiceSlot<report::DailyReport> report;
};

}  // namespace wb
