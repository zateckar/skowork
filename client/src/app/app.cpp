// The host process (client/desktop-host): one instance, the tray, the main loop and quitting. The capabilities are the
// modules in app/modules (restructure-client-composition D3); this file starts them, ticks them and stops them.
#include "app/app.h"

#include "app/agent_service.h"
#include "app/build_info.h"
#include "app/module.h"
#include "app/module_context.h"
#include "app/modules/modules.h"
#include "base/json.h"
#include "base/strings.h"
#include "host/app_window.h"
#include "host/registration.h"
#include "host/tray.h"
#include "platform/pipe.h"
#include "platform/win.h"
#include "storage/withdrawal_outbox.h"
#include "telemetry/service.h"

#include <wtsapi32.h>

#include <atomic>
#include <chrono>
#include <memory>

namespace wb {
namespace {

constexpr char kLog[] = "app";
constexpr wchar_t kWindowClass[] = L"SkoworkHost";
constexpr UINT_PTR kTickTimer = 1;
constexpr int kHandoffTimeoutMs = 15'000;  // the first instance may still be starting

long long steady_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

class App {
public:
    explicit App(LaunchArgs launch) : ctx_(std::move(launch), ui_pool_, pool_) {
        ctx_.quit = [this](bool force) { quit(force); };
        ctx_.status = [this] { return status(); };
        add_modules(modules_, ctx_);
    }

    int run(HINSTANCE inst, std::unique_ptr<PipeServer> pipe);
    LRESULT handle_message(HWND h, UINT m, WPARAM w, LPARAM l);

private:
    void create_host_window(HINSTANCE inst);
    Status open_data_root();
    void start();
    void tick();
    json status() const;
    void quit(bool force);
    void shutdown();
    void report_started() const;
    // Runs the closures still queued for the main thread once its loop has ended and the modules are released; each checks
    // that what it needs is still there.
    static void run_queued();

    // Two pools (desktop-host Background Work Off The UI Thread): UI requests of the window, and background work.
    ThreadPool ui_pool_{4};
    ThreadPool pool_{2};
    ModuleContext ctx_;
    ModuleHost modules_{[](const std::string& line) { log::warn(kLog, line); }};
    std::unique_ptr<PipeServer> pipe_;
    std::unique_ptr<Tray> tray_;
    HWND hwnd_ = nullptr;
    unsigned ticks_ = 0;
    std::atomic<bool> quitting_{false};
};

LRESULT CALLBACK host_wnd_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == MainThread::kRunMessage) {
        MainThread::run(l);
        return 0;
    }
    if (auto* app = reinterpret_cast<App*>(::GetWindowLongPtrW(h, GWLP_USERDATA))) return app->handle_message(h, m, w, l);
    return ::DefWindowProcW(h, m, w, l);
}

LRESULT App::handle_message(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (tray_ && tray_->handle_message(m, w, l)) return 0;
    const auto unsaved = [this] {
        const auto window = ctx_.services.window.get();
        return window && window->has_unsaved_generated_state();
    };
    switch (m) {
    case WM_TIMER:
        if (w == kTickTimer) tick();
        return 0;
    case WM_WTSSESSION_CHANGE:
        if (w == WTS_SESSION_UNLOCK) ctx_.bus.publish(events::SessionUnlocked{});
        return 0;
    case WM_POWERBROADCAST:
        // Resumed from sleep: missed firings are caught up now (client/scheduler Missed Run Catch-Up).
        if (w == PBT_APMRESUMEAUTOMATIC || w == PBT_APMRESUMESUSPEND) tick();
        return TRUE;
    case WM_QUERYENDSESSION:
        if (!unsaved()) return TRUE;
        ctx_.services.window.get()->close();  // show the pending-draft warning; the user may retry shutdown after deciding
        return FALSE;
    case WM_ENDSESSION:
        if (w) {
            if (unsaved()) log::warn(kLog, "forced session shutdown with generated surface writes outstanding");
            quit(true);
        }
        return 0;
    default: return ::DefWindowProcW(h, m, w, l);
    }
}

void App::create_host_window(HINSTANCE inst) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = host_wnd_proc;
    wc.hInstance = inst;
    wc.lpszClassName = kWindowClass;
    ::RegisterClassExW(&wc);
    hwnd_ = ::CreateWindowExW(WS_EX_TOOLWINDOW, kWindowClass, L"Skowork host", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    ::SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    MainThread::init(hwnd_);

    Tray::Callbacks cb;
    cb.open = [this] { ctx_.open_window({}); };
    cb.new_thread = [this] { ctx_.open_window("#/threads/new"); };
    cb.pause = [this](int minutes) {
        ctx_.gate.pause_for(static_cast<std::int64_t>(minutes) * 60);
        tick();
    };
    cb.status = [this] { ctx_.open_window("#/status"); };
    cb.active_runs = [this] {  // Tray Presence
        const auto agent = ctx_.services.agent.get();
        return agent ? static_cast<int>(agent->executing_runs()) : 0;
    };
    cb.quit = [this] { quit(false); };
    tray_ = std::make_unique<Tray>(hwnd_, std::move(cb));
}

// The data root, the shared items still to be withdrawn, and the log in it.
Status App::open_data_root() {
    auto root = DataRoot::open(ctx_.launch.data_root ? std::optional<std::filesystem::path>(*ctx_.launch.data_root) : std::nullopt);
    if (!root) return root.error();
    const auto pending = WithdrawalOutbox(root->file("withdrawals.dpapi")).load();
    if (!pending) return pending.error();
    ctx_.root = *root;
    ctx_.pending_remote_removals = static_cast<int>(pending->entries.size());
    log::init(log::Options{root->logs()});
    log::info(kLog, std::string("Skowork ") + kVersion + " (" + kChannel + ", " + kCommit + ") starting");
    if (!root->transition_note().empty()) log::warn(kLog, "data root transition: " + root->transition_note());
    return {};
}

void App::start() {
    if (const std::string problem = modules_.order_problem(); !problem.empty()) log::error(kLog, "module order: " + problem);
    modules_.register_rpc_all();
    modules_.start_all();
    modules_.ready_all();
    pipe_->start([this](const std::string& request) { return ctx_.rpc.handle_pipe_request(request); });
    ::WTSRegisterSessionNotification(hwnd_, NOTIFY_FOR_THIS_SESSION);  // unlock for session Triggers
    ::SetTimer(hwnd_, kTickTimer, 1000, nullptr);
    tick();
    report_started();
    if (!ctx_.launch.background) ctx_.open_window(ctx_.launch.route);
}

void App::report_started() const {
    const auto telemetry = ctx_.services.telemetry.get();
    if (!telemetry) return;
    long long startup_ms = 0;
    FILETIME created{}, exited{}, kernel{}, user{};
    if (::GetProcessTimes(::GetCurrentProcess(), &created, &exited, &kernel, &user)) {
        FILETIME now{};
        ::GetSystemTimeAsFileTime(&now);
        const auto ticks = [](const FILETIME& t) { return (static_cast<long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
        startup_ms = (ticks(now) - ticks(created)) / 10'000;
    }
    telemetry->emit(telemetry::Event::client_started, {{telemetry::Attr::process_startup_ms, startup_ms},
                                                       {telemetry::Attr::network_enforcement, ctx_.network_enforcement}});
}

// Once a second on the main thread.
void App::tick() {
    const auto agent = ctx_.services.agent.get();
    const auto telemetry = ctx_.services.telemetry.get();
    const int running = agent ? static_cast<int>(agent->executing_runs()) : 0;
    const int actions = agent ? static_cast<int>(agent->runtime().pending_actions().size()) : 0;
    tray_->set(compute_tray_state(ctx_.connected(), ctx_.gate.paused(), actions, running), actions, running, ctx_.gate.paused(),
               telemetry && telemetry->content_active(), static_cast<int>(ctx_.messaging_unread.load()));
    modules_.tick_all(++ticks_);
}

json App::status() const {
    json j;
    modules_.add_status_all(j);
    j["tray"] = tray_ ? to_string(tray_->state()) : "none";
    json stopped = json::array();
    for (const auto& m : modules_.states())
        if (!m.started) stopped.push_back({{"name", m.name}, {"reason", m.reason}});
    j["modules_not_running"] = std::move(stopped);
    return j;
}

void App::quit(bool force) {
    if (force) {
        quitting_ = true;
        MainThread::post([] { ::PostQuitMessage(0); });
        return;
    }
    if (quitting_.exchange(true)) return;
    MainThread::post([this] {
        auto finish = [this](bool allowed) {
            if (allowed) ::PostQuitMessage(0);
            else quitting_ = false;
        };
        if (const auto window = ctx_.services.window.get()) window->confirm_shutdown(std::move(finish));
        else finish(true);
    });
}

void App::run_queued() {
    MSG msg;
    while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        if (msg.message == MainThread::kRunMessage) MainThread::run(msg.lParam);
}

void App::shutdown() {
    log::info(kLog, "quitting");
    // fix-client-quit D3: a step that holds up quitting for a second or more is logged by name.
    const auto took = [](const std::string& step, long long ms) {
        if (ms >= 1000) log::warn(kLog, "quitting: " + step + " took " + std::to_string(ms) + " ms");
    };
    modules_.begin_stop_all(took, steady_ms);
    modules_.stop_all(took, steady_ms);
    // Queued work uses the modules' services, so those go only after the pools have drained.
    const long long begin = steady_ms();
    pipe_->stop();
    ui_pool_.shutdown();
    pool_.shutdown();
    took("queued work", steady_ms() - begin);
    modules_.release_all(took, steady_ms);
    run_queued();
    tray_.reset();
    if (!ctx_.wipe_on_exit) {
        log::info(kLog, "stopped");
        log::shutdown();
        return;
    }
    log::info(kLog, "delete everything: wiping the data root");
    log::shutdown();
    // Clears the wipe intent only after the wipe succeeded; otherwise the next start completes it first.
    if (Status s = WithdrawalOutbox(ctx_.data().file("withdrawals.dpapi")).finish_interrupted_wipe([this] { return ctx_.data().wipe(); }); !s)
        ::OutputDebugStringA(("Skowork wipe failed: " + s.error().message).c_str());
}

int App::run(HINSTANCE inst, std::unique_ptr<PipeServer> pipe) {
    pipe_ = std::move(pipe);
    create_host_window(inst);
    if (Status s = open_data_root(); !s) {
        const std::wstring msg = L"Skowork cannot use its data folder:\n\n" + widen(s.error().message);
        ::MessageBoxW(nullptr, msg.c_str(), L"Skowork", MB_OK | MB_ICONERROR);
        tray_.reset();
        ::DestroyWindow(hwnd_);
        return 1;
    }
    if (!ctx_.launch.no_register) {
        const auto reg = ensure_registration(exe_path());
        if (reg.run_repaired) log::info(kLog, "repaired per-user registration");
        if (!reg.ok) log::warn(kLog, "per-user registration could not be written");
    }
    start();

    MSG msg;
    while (::GetMessageW(&msg, nullptr, 0, 0) > 0) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }
    ::KillTimer(hwnd_, kTickTimer);
    ::WTSUnRegisterSessionNotification(hwnd_);
    shutdown();
    ::SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
    ::DestroyWindow(hwnd_);
    return 0;
}

}  // namespace

LaunchArgs parse_launch_args(const std::vector<std::wstring>& args) {
    LaunchArgs la;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::wstring& a = args[i];
        const bool has_next = i + 1 < args.size();
        if (a == L"--background") la.background = true;
        else if (a == L"--route" && has_next) la.route = narrow(args[++i]);
#ifdef SKOWORK_DEV_ENDPOINTS
        else if (a == L"--data-root" && has_next) la.data_root = args[++i];
        else if (a == L"--pipe-name" && has_next) la.pipe_name = args[++i];
        else if (a == L"--config" && has_next) la.config_file = args[++i];
        else if (a == L"--no-register") la.no_register = true;
        else if (a == L"--generated-surfaces") la.generated_surfaces = true;
#endif
    }
    return la;
}

int run_app(HINSTANCE inst, const std::vector<std::wstring>& args) {
    LaunchArgs launch = parse_launch_args(args);
    const std::wstring pipe_name = launch.pipe_name ? L"\\\\.\\pipe\\" + *launch.pipe_name : default_pipe_name();

    // Single instance: the first process owns the pipe; later ones hand their arguments over and exit.
    auto pipe = PipeServer::create(pipe_name);
    if (!pipe) {
        if (pipe.error().code != "exists") return 1;
        ::AllowSetForegroundWindow(ASFW_ANY);
        json jargs = json::array();
        for (const auto& a : args) jargs.push_back(narrow(a));
        const json req = {{"jsonrpc", "2.0"}, {"id", 1}, {"method", contract::methods::app_handoff.str()}, {"params", {{"args", jargs}}}};
        return pipe_call(pipe_name, req.dump(), kHandoffTimeoutMs) ? 0 : 3;
    }
    App app(std::move(launch));
    return app.run(inst, std::move(*pipe));
}

}  // namespace wb
