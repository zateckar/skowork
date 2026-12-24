// client/user-messaging (add-user-messaging design D4): the service on app.db, calling control-plane/user-messaging through
// the control plane client while the control channel is connected; Presence and the messages.* tools.
#include "app/messaging_rpc.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "channel/control_channel.h"
#include "channel/control_plane.h"
#include "inbox/inbox_service.h"
#include "messaging/messaging.h"
#include "storage/app_store.h"

namespace wb {
namespace {

class MessagingModule final : public HostModule {
public:
    explicit MessagingModule(ModuleContext& host)
        : HostModule(host, module_names::messaging, {module_names::storage, module_names::identity, module_names::agent}) {}

    Status start() override {
        store_ = svc_.store.get();
        messaging_ = publish_until_stop(svc_.messaging, std::make_shared<messaging::MessagingService>(store_->db(), env()));
        add_tools(host_, messaging_->tools(), "messages tool");
        register_messaging_rpc(host_.rpc, svc_.messaging.getter());
        host_.messaging_unread = messaging_->unread_total();
        // Pushes are handled off the channel thread.
        const auto channel = svc_.channel.get();
        for (const auto type : {contract::push::chat_message, contract::push::chat_changed, contract::push::presence_changed})
            channel->on_push(type, [this, type](const PushEnvelope& e) {
                host_.pool.post([this, type, payload = e.payload] {
                    if (const auto m = svc_.messaging.get()) m->on_push(type, payload);
                    if (type == contract::push::chat_message) host_.bus.publish(events::ChatMessageReceived{payload});
                });
            });
        on<events::ConnectionChanged>([this](const events::ConnectionChanged& e) {
            host_.pool.post([this, up = e.up] { connection_changed(up); });
        });
        // policy.messaging.mode may have changed: catch up when it is on, and the view shows the state.
        on<events::PolicyChanged>([this](const events::PolicyChanged&) {
            host_.pool.post([this] { connection_changed(host_.connected()); });
        });
        return {};
    }

    void tick(unsigned t) override {
        // Own Presence: the time since the last keyboard or mouse input, every 30 seconds.
        if (t % 30 != 10) return;
        LASTINPUTINFO lii{};
        lii.cbSize = sizeof lii;
        const long long idle = ::GetLastInputInfo(&lii) ? static_cast<long long>(::GetTickCount() - lii.dwTime) : 0;
        host_.pool.post([this, idle] {
            if (const auto m = svc_.messaging.get()) m->tick(idle);
        });
    }

    void on_release() override {
        messaging_.reset();
        store_.reset();
    }

    void add_status(json& j) const override {
        const auto m = svc_.messaging.get();
        j["messaging"] = {{"available", m != nullptr}, {"enabled", m && m->enabled()}, {"unread", host_.messaging_unread.load()},
                          {"busy", m && m->busy()}};
    }

private:
    void connection_changed(bool up) const {
        if (const auto m = svc_.messaging.get()) m->connection_changed(up);
    }

    messaging::MessagingEnv env() {
        messaging::MessagingEnv me;
        me.api = [this](const std::string& method, const std::string& path, const json& body, bool installation) {
            return call(method, path, body, installation);
        };
        me.connected = [this] { return host_.connected(); };
        me.enabled = [this] {
            const auto p = host_.policy();
            return !p || p->string("messaging.mode", "on") != "off";
        };
        me.me = [this] { return host_.user_principal(); };
        me.changed = [this](const json& e) {
            host_.messaging_unread = jint(e, "unread");
            if (const auto inbox = svc_.inbox.get()) inbox->chat_changed(jstr(e, "chat"));  // the Chat's Inbox entry
            host_.notify(contract::events::messaging_changed, e);
        };
        return me;
    }

    Result<json> call(const std::string& method, const std::string& path, const json& body, bool installation) const {
        const auto cp = svc_.control_plane.get();
        const auto channel = svc_.channel.get();
        if (!cp || !channel || !channel->connected()) return make_error("offline", "The control plane is not connected.");
        CallOptions o;
        if (installation) o.headers.emplace_back("X-Skowork-Installation", channel->installation_id());
        auto r = cp->call(method, "/api/v1/messaging/" + path, body.is_null() ? std::string{} : body.dump(), o);
        if (!r) return r.error();
        auto j = parse_json(r->body);
        if (r->status < 200 || r->status >= 300) {
            const json* e = j ? jobj(*j, "error") : nullptr;
            return make_error(e && !jstr(*e, "code").empty() ? jstr(*e, "code") : "http_" + std::to_string(r->status),
                              e ? jstr(*e, "message", "HTTP " + std::to_string(r->status)) : "HTTP " + std::to_string(r->status));
        }
        return j ? std::move(*j) : json(nullptr);
    }

    std::shared_ptr<AppStore> store_;
    std::shared_ptr<messaging::MessagingService> messaging_;
};

}  // namespace

std::unique_ptr<CapabilityModule> make_messaging_module(ModuleContext& host) { return std::make_unique<MessagingModule>(host); }

}  // namespace wb
