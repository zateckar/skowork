// The window, its toasts, and the bridge that sends host events to it (client/desktop-host On-Demand UI Window;
// restructure-client-composition D2).
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "app/native_window.h"
#include "base/strings.h"
#include "host/toast.h"
#include "inbox/inbox_service.h"
#include "platform/win.h"

namespace wb {
namespace {

class WindowModule final : public HostModule {
public:
    explicit WindowModule(ModuleContext& host) : HostModule(host, module_names::window) {}

    void register_rpc() override {
        host_.rpc.add(methods::app_activate, RpcExposure::ui_and_pipe, [this](const json& p) -> Result<json> {
            host_.open_window(jstr(p, "route"));
            return json{{"ok", true}};
        });
        host_.rpc.add(methods::app_handoff, RpcExposure::ui_and_pipe, [this](const json& p) -> Result<json> {
            std::vector<std::wstring> args;
            if (const json* a = jarr(p, "args"))
                for (const auto& x : *a)
                    if (x.is_string()) args.push_back(widen(x.get<std::string>()));
            const LaunchArgs launch = parse_launch_args(args);
            if (!launch.background) host_.open_window(launch.route);
            return json{{"ok", true}};
        });
#ifdef SKOWORK_DEV_ENDPOINTS
        host_.rpc.add(methods::dev_ui, RpcExposure::ui_and_pipe, [this](const json& p) -> Result<json> {
            return on_main_thread([this, action = jstr(p, "action"), route = jstr(p, "route")] {
                const auto w = svc_.window.get();
                if (w && action == "open") w->open(route);
                else if (w && action == "close") w->close();
                return json{{"open", w && w->is_open()}};
            }, "ui");
        });
        // Toasts shown, Windows' Action Center count for the AUMID, the Thread the window shows in focus; "activate"
        // runs the click handling of a toast for that Thread.
        host_.rpc.add(methods::dev_toasts, RpcExposure::ui_and_pipe, [this](const json& p) -> Result<json> {
            return on_main_thread([this, activate = jstr(p, "activate")] {
                const auto toasts = svc_.toasts.get();
                const auto window = svc_.window.get();
                const auto inbox = svc_.inbox.get();
                if (!activate.empty() && toasts) toasts->activate(activate);
                return json{{"shown", toasts ? toasts->shown_threads() : std::vector<std::string>{}},
                            {"history", toasts ? toasts->history_count() : -1},
                            {"setting", toasts ? toasts->setting() : std::string("unavailable")},
                            {"window_open", window && window->is_open()},
                            {"open_thread", inbox ? inbox->open_thread() : std::string{}},
                            {"focused_thread", inbox ? inbox->focused_thread() : std::string{}}};
            }, "toasts");
        });
#endif
    }

    Status start() override {
        window_ = publish_until_stop<AppWindow>(svc_.window, std::make_shared<NativeAppWindow>(host_.rpc, host_.ui_pool, host_.pool));
        toasts_ = publish_until_stop(svc_.toasts, std::make_shared<ToastNotifier>([this](const std::string& thread_id) {
            // Agenda reminders carry a route (#/agenda, #/threads/<id>); every other toast carries a Thread.
            if (const auto w = svc_.window.get()) w->open(starts_with(thread_id, "#/") ? thread_id : "#/threads/" + thread_id);
        }));
        on<events::WindowNotice>([this](const events::WindowNotice& n) {
            MainThread::post([this, n] {
                if (const auto w = svc_.window.get(); w && w->is_open()) w->emit(n.event, n.data);
            });
        });
        on<events::StatusChanged>([this](const events::StatusChanged&) { MainThread::post([this] { push_status(false); }); });
        return {};
    }

    void tick(unsigned) override { push_status(true); }

    void on_stop() override {
        if (toasts_) toasts_->clear();  // toasts never outlive the host that handles their clicks (add-work-inbox D6)
        if (window_) window_->close_for_shutdown();
    }
    void on_release() override {
        toasts_.reset();
        window_.reset();
    }

private:
    // Sends the status to an open window (main thread): always, or only when it differs from the last one sent.
    void push_status(bool only_when_changed) {
        const auto w = svc_.window.get();
        if (!w || !w->is_open()) return;
        const json s = host_.status();
        std::string dump = s.dump();
        if (only_when_changed && dump == last_status_) return;
        last_status_ = std::move(dump);
        w->emit(contract::events::status, s);
    }

    std::shared_ptr<AppWindow> window_;
    std::shared_ptr<ToastNotifier> toasts_;
    std::string last_status_;  // main thread only
};

}  // namespace

std::unique_ptr<CapabilityModule> make_window_module(ModuleContext& host) { return std::make_unique<WindowModule>(host); }

}  // namespace wb
