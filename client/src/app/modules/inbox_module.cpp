// client/work-inbox (add-work-inbox): the Inbox on app.db, its toasts, its part of the forget cascade, and the live Run
// events for the window.
#include "app/agent_service.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "app/run_event_relay.h"
#include "host/app_window.h"
#include "inbox/inbox_service.h"
#include "skills/catalog.h"
#include "storage/app_store.h"

#include <chrono>
#include <thread>

namespace wb {
namespace {

long long steady_millis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

class InboxModule final : public HostModule {
public:
    explicit InboxModule(ModuleContext& host)
        : HostModule(host, module_names::inbox, {module_names::storage, module_names::agent, module_names::tools}) {}

    Status start() override {
        agent_ = svc_.agent.get();
        store_ = svc_.store.get();
        inbox::InboxEnv env;
        env.runtime = &agent_->runtime();
        env.emit = [this](contract::WindowEvent event, const json& data) { host_.notify(event, data); };
        env.notify = [this](const std::string& title, const std::string& body, const std::string& thread_id) { host_.toast(title, body, thread_id); };
        env.policy_value = [this](const std::string& key) { return host_.policy_value(key); };
        env.extract = svc_.extractor.get()->extract;
        env.language = [this] { return host_.ui_language(); };
        env.forget = [this](const std::string& type, const std::string& id) { return host_.forget.forget(type, id); };
        env.skills = [this] {
            json out = json::array();
            if (const auto catalog = svc_.skill_catalog.get())
                for (const auto& u : catalog->usable())
                    out.push_back({{"name", u.skill.manifest.name}, {"description", u.skill.manifest.description}});
            return out;
        };
        // Chats are Inbox entries while messaging is on (add-chats-in-inbox design D1).
        env.chats_listed = [this] {
            const auto p = host_.policy();
            return !p || p->string("messaging.mode", "on") != "off";
        };
        inbox_ = publish(svc_.inbox, std::make_shared<inbox::InboxService>(store_->db(), std::move(env)));
        host_.forget.on_forget("thread", "work-inbox", [this](const std::string& id) { return inbox_->delete_thread(id); });
        // The Inbox is handed the event first; it records it on its own thread.
        on<events::RunEventEmitted>([this](const events::RunEventEmitted& e) {
            inbox_->on_event(e.event);
            relay(e.event);
        });
        inbox_->register_rpc(host_.rpc, kUiAndDevPipe);
#ifdef SKOWORK_DEV_ENDPOINTS
        inbox_->register_dev_rpc(host_.rpc);
#endif
        return {};
    }

    void tick(unsigned) override {
        const auto w = svc_.window.get();
        if (!w || !w->is_open()) inbox_->set_focus({}, false);  // a closed window has no Thread in focus
    }

    void on_release() override {
        inbox_.reset();
        store_.reset();
        agent_.reset();
    }

private:
    // Live Run events to the window: deltas merge per interval and skip Threads that are not open (fix-feed-live-updates
    // design D3). Called on the thread that emits the event; keeps a background wait for the deltas it holds back.
    void relay(const json& e) {
        std::vector<json> ready;
        bool wait = false;
        {
            const std::lock_guard lock(relay_mx_);
            ready = relay_.offer(e, steady_millis(), inbox_->open_thread() == jstr(e, "thread_id"));
            wait = relay_.pending() && !relay_waiting_;
            if (wait) relay_waiting_ = true;
        }
        for (json& r : ready) host_.notify(contract::events::run_event, std::move(r));
        if (wait) host_.pool.post([this] { flush_relay(); });
    }

    void flush_relay() {
        for (;;) {
            long long due = 0;
            {
                const std::lock_guard lock(relay_mx_);
                if (!relay_.pending()) {
                    relay_waiting_ = false;
                    return;
                }
                due = relay_.next_due();
            }
            const long long wait = due - steady_millis();
            if (wait > 0) std::this_thread::sleep_for(std::chrono::milliseconds(wait));
            std::vector<json> ready;
            {
                const std::lock_guard lock(relay_mx_);
                ready = relay_.due(steady_millis());
            }
            for (json& r : ready) host_.notify(contract::events::run_event, std::move(r));
        }
    }

    std::shared_ptr<AgentService> agent_;
    std::shared_ptr<AppStore> store_;
    std::shared_ptr<inbox::InboxService> inbox_;
    std::mutex relay_mx_;
    RunEventRelay relay_;
    bool relay_waiting_ = false;  // a background wait for the next pending delta is queued or running
};

}  // namespace

std::unique_ptr<CapabilityModule> make_inbox_module(ModuleContext& host) { return std::make_unique<InboxModule>(host); }

}  // namespace wb
