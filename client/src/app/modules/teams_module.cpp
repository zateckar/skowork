// client/teams-chats (add-local-outlook-and-teams design D4-D6): the service reads a private snapshot of the new Teams
// cache; its events feed knowledge (Source teams), triage and the Agenda (kind teams). Its tools are read-only.
#include "app/mail_trust.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "platform/win.h"
#include "storage/app_store.h"

namespace wb {
namespace {

class TeamsModule final : public HostModule {
public:
    explicit TeamsModule(ModuleContext& host) : HostModule(host, module_names::teams, {module_names::storage, module_names::agent}) {}

    Status start() override {
        store_ = svc_.store.get();
        trust_ = svc_.mail_trust.get();
        teams::TeamsEnv te;
        te.db = &store_->db();
        te.clock = &system_clock();
        te.policy = [this](const std::string& key) { return host_.policy_value(key); };
        te.local_app_data = std::filesystem::path(local_appdata());
        te.private_dir = host_.data().root() / L"teams-cache";
        te.account = [this] {
            const auto mail = svc_.mail.get();
            return mail ? mail->account() : std::string{};
        };
        te.paused = [this] { return host_.gate.paused(); };
        te.changed = [this] { host_.notify(contract::events::teams_changed); };
        te.sender_origin = [this](const std::string& name, const std::string& address, bool mine) { return trust_->sender_origin(name, address, mine); };
        teams_ = publish(svc_.teams, std::make_shared<teams::TeamsService>(std::move(te)));
        add_tools(host_, teams_->tools(), "teams tool");
        teams_->on_event([this](const teams::TeamsEvent& e) { host_.pool.post([this, e] { host_.bus.publish(events::TeamsEventSeen{e}); }); });
        host_.forget.on_forget("source", "teams-chats", [this](const std::string& id) { return id == "teams" ? teams_->forget() : Status{}; });
        register_methods();
        return {};
    }

    void ready() override { teams_->start(); }

    // Its sync thread uses the store, the mail account and the pool.
    void on_stop() override {
        if (teams_) teams_->stop();
    }
    void on_release() override {
        teams_.reset();
        trust_.reset();
        store_.reset();
    }

private:
    void register_methods() {
        const ServiceMethods<teams::TeamsService> m(host_.rpc, RpcExposure::ui, svc_.teams.getter(), "Teams chats are not available.");
        m.add(methods::teams_status, [](teams::TeamsService& t, const json&) -> Result<json> { return t.status(); });
        m.add_status(methods::teams_configure, [](teams::TeamsService& t, const json& p) { return t.configure(p); });
        m.add_status(methods::teams_exclude,
                     [](teams::TeamsService& t, const json& p) { return t.exclude(jstr(p, "conversation_id"), jbool(p, "excluded", true)); });
        m.add(methods::teams_conversations, [](teams::TeamsService& t, const json&) -> Result<json> {
            json out = json::array();
            for (const auto& id : t.conversation_ids())
                if (auto c = t.conversation(id)) out.push_back({{"id", id}, {"name", t.display_name(*c)}, {"type", c->type}});
            return json{{"conversations", out}};
        });
        m.add(methods::teams_sync, [](teams::TeamsService& t, const json&) -> Result<json> {
            t.request_sync();
            return json::object();
        });
        host_.rpc.add(methods::teams_forget, RpcExposure::ui, [this](const json&) { return rpc_reply(host_.forget.forget("source", "teams")); });
    }

    std::shared_ptr<AppStore> store_;
    std::shared_ptr<MailTrust> trust_;
    std::shared_ptr<teams::TeamsService> teams_;
};

}  // namespace

std::unique_ptr<CapabilityModule> make_teams_module(ModuleContext& host) { return std::make_unique<TeamsModule>(host); }

}  // namespace wb
