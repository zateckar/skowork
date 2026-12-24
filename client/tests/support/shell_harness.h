// The native window under test (shell_test.cpp): the window on its own thread, a UI Automation reader that sees it like
// a screen reader, the inbox fixture the window calls, and queries of single elements. Each test file gets its own copy
// (anonymous namespace).
#pragma once

#include <uiautomation.h>

#include <chrono>
#include <condition_variable>
#include <functional>
#include <future>
#include <map>
#include <string>
#include <thread>

#include "host/rpc.h"
#include "platform/com.h"
#include "shell/main_window.h"
#include "shell/shell.h"
#include "support/inbox_harness.h"
#include "ui/window.h"

namespace {

constexpr CLSID kCUIAutomation8 = {0xe22ad333, 0xb25f, 0x460c, {0x83, 0xd0, 0x05, 0x81, 0x10, 0x73, 0x95, 0xc9}};
const ui::SystemColors kSys{0xFFFFFF, 0x000000, 0x0078D7, 0xFFFFFF, 0x0066CC, 0x6D6D6D, 0xF0F0F0, 0x000000};
constexpr UINT kRunSync = WM_APP, kRunPosted = WM_APP + 1;

// The window on its own thread with a message loop, wired to an RpcRegistry like the app wires it.
class ShellThread {
public:
    ShellThread(RpcRegistry& rpc, int width, std::function<long long()> now, bool show = false, bool async_rpc = false,
                std::string lang = "en", bool high_contrast = false) {
        thread_ = std::thread([this, &rpc, width, now, show, async_rpc, lang, high_contrast] {
            const wb::com_init com(COINIT_APARTMENTTHREADED);
            // The app is per-monitor DPI aware (its manifest); this test process is not.
            ::SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            WNDCLASSW wc{};
            wc.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
                if (m == kRunSync) {
                    (*reinterpret_cast<std::function<void()>*>(l))();
                    return 0;
                }
                if (m == kRunPosted) {
                    std::unique_ptr<std::function<void()>> f(reinterpret_cast<std::function<void()>*>(l));
                    (*f)();
                    return 0;
                }
                return ::DefWindowProcW(h, m, w, l);
            };
            wc.hInstance = ::GetModuleHandleW(nullptr);
            wc.lpszClassName = L"WbShellTestRunner";
            ::RegisterClassW(&wc);
            runner_ = ::CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
            link_ = std::make_unique<shell::AsyncLink>(
                [this, &rpc](contract::Method m) -> shell::AsyncLink::Handler {
                    {
                        std::lock_guard<std::mutex> l(calls_mx_);
                        ++calls_[m];
                    }
                    const auto h = rpc.find(m, false);
                    return h ? *h : shell::AsyncLink::Handler{};
                },
                [this, async_rpc](std::function<void()> f) {
                    if (!async_rpc) return f();
                    std::lock_guard<std::mutex> l(workers_mx_);
                    workers_.emplace_back(std::move(f));
                }, [this](std::function<void()> f) { post(std::move(f)); });
            shell::MainWindow::Options o;
            o.lang = lang;
            o.width = width;
            o.height = 730;  // the client area of the golden images
            o.show = show;  // shown only to measure: an in-process UI Automation client must not get its events
            o.theme = ui::make_theme(false, high_contrast, kSys);
            o.post = [this](std::function<void()> f) { post(std::move(f)); };
            o.now = now;
            o.pick_files = [this] { return picks; };
            o.pick_folder = [this] { return picked_folder; };
            o.copy_text = [this](const std::string& s) {
                copied = s;
                return true;
            };
            o.save_file = [this](const std::wstring& suggested) {
                suggested_name = suggested;
                return save_path;
            };
            // Image decoding on worker threads, as the app does on its pool; joined before the window goes.
            o.background = [this](std::function<void()> f) {
                std::lock_guard<std::mutex> l(workers_mx_);
                workers_.emplace_back(std::move(f));
            };
            main_ = std::make_unique<shell::MainWindow>(*link_, o);
            {
                std::lock_guard<std::mutex> l(m_);
                ready_ = true;
            }
            cv_.notify_all();
            MSG msg;
            while (::GetMessageW(&msg, nullptr, 0, 0) > 0) {
                ::TranslateMessage(&msg);
                ::DispatchMessageW(&msg);
            }
            main_.reset();
            link_.reset();
            ::DestroyWindow(runner_);
        });
        std::unique_lock<std::mutex> l(m_);
        cv_.wait(l, [this] { return ready_; });
    }
    ~ShellThread() {
        join_workers();
        run([] { ::PostQuitMessage(0); });
        thread_.join();
    }
    void join_workers() {
        std::lock_guard<std::mutex> l(workers_mx_);
        for (auto& t : workers_)
            if (t.joinable()) t.join();
    }
    void run(std::function<void()> f) { ::SendMessageW(runner_, kRunSync, 0, reinterpret_cast<LPARAM>(&f)); }
    void post(std::function<void()> f) {
        ::PostMessageW(runner_, kRunPosted, 0, reinterpret_cast<LPARAM>(new std::function<void()>(std::move(f))));
    }
    shell::MainWindow& main() { return *main_; }
    shell::Shell& shell() { return *main_->shell(); }
    // Waits until the messages already posted to the window thread (the window's layout among them) are handled.
    void settle() {
        std::promise<void> done;
        post([&done] { done.set_value(); });
        done.get_future().wait();
    }
    // The window for a UI Automation client, after the pending layout (clients see the laid-out structure).
    HWND hwnd() {
        settle();
        HWND h = nullptr;
        run([&] { h = main_->window() ? main_->window()->hwnd() : nullptr; });
        return h;
    }
    // Runs pred on the window thread until it holds.
    bool until(std::function<bool()> pred, int ms = 5000) {
        for (int waited = 0; waited < ms; waited += 20) {
            bool ok = false;
            run([&] { ok = pred(); });
            if (ok) return true;
            std::this_thread::sleep_for(20ms);
        }
        return false;
    }
    // Invokes a control on the window thread, as its Invoke pattern does. Not through UI Automation from this
    // process: invoking raises events (Invoked, focus, the rich edit's own), and a client in the window's process
    // stalls when the window thread raises one (see uia_test.cpp, which covers the Invoke pattern itself).
    // Views rebuild their nodes when they reload, so an element can be missing for a moment: retry briefly.
    bool invoke(const std::string& id) {
        for (int waited = 0;; waited += 20) {
            const bool done = with(id, [](ui::Node& n) {
                if (!n.can_invoke()) return false;
                n.invoke();
                return true;
            });
            if (done || waited >= 1000) return done;
            std::this_thread::sleep_for(20ms);
        }
    }
    // Expands or collapses an element (ExpandCollapse), on the window thread for the same reason.
    bool expand(const std::string& id, bool on = true) {
        return with(id, [on](ui::Node& n) {
            if (n.expand_state() < 0) return false;
            n.set_expanded(on);
            return true;
        });
    }
    // Runs f on the element with the automation id, on the window thread; false when there is none.
    bool with(const std::string& id, const std::function<bool(ui::Node&)>& f) {
        bool ok = false;
        run([&] {
            std::function<ui::Node*(ui::Node&)> find = [&](ui::Node& n) -> ui::Node* {
                if (n.automation_id() == id) return &n;
                for (const auto& c : n.children())
                    if (ui::Node* r = find(*c)) return r;
                return nullptr;
            };
            if (ui::Node* n = find(main_->window()->tree().root())) {
                ok = f(*n);
                main_->window()->render();
            }
        });
        return ok;
    }
    void key(unsigned k, bool ctrl = false, bool shift = false) {
        run([&] { main_->window()->dispatch_key({k, shift, ctrl, false}); });
    }
    // Types into a text field as the user would: the text, then the field's change notification.
    void type(const std::string& id, const std::u16string& text) {
        with(id, [&](ui::Node& n) {
            auto& f = static_cast<ui::TextField&>(n);
            f.set_text(text);
            if (f.on_change) f.on_change();
            return true;
        });
    }
    // A key pressed in a text field (Enter, Ctrl+Enter, Up, Down); true when the field's owner handled it.
    bool field_key(const std::string& id, unsigned k, bool ctrl = false) {
        return with(id, [&](ui::Node& n) {
            auto& f = static_cast<ui::TextField&>(n);
            return f.on_key_down && f.on_key_down({k, false, ctrl, false});
        });
    }
    // Whether an element with the automation id is in the tree. The tree belongs to the window thread, which may be
    // rebuilding it: a call from another thread runs there.
    bool exists(const std::string& id) {
        if (std::this_thread::get_id() != thread_.get_id()) {
            bool found = false;
            run([&] { found = exists(id); });
            return found;
        }
        std::function<bool(ui::Node&)> find = [&](ui::Node& n) {
            if (n.automation_id() == id) return true;
            for (const auto& c : n.children())
                if (find(*c)) return true;
            return false;
        };
        return find(main_->window()->tree().root());
    }
    // The files the composer's Attach files picks (set before invoking it).
    std::vector<std::wstring> picks;
    std::wstring picked_folder;  // the folder picker's answer (Settings > Files)
    std::string copied;  // the last text copied to the clipboard (window thread)
    std::wstring save_path, suggested_name;  // Save as: the path to answer with, and the name the window suggested
    // How often the window called a host method.
    int calls(contract::Method method) {
        std::lock_guard<std::mutex> l(calls_mx_);
        const auto it = calls_.find(method);
        return it == calls_.end() ? 0 : it->second;
    }

private:
    std::mutex calls_mx_;
    std::map<contract::Method, int> calls_;
    std::mutex workers_mx_;
    std::vector<std::thread> workers_;
    std::thread thread_;
    std::mutex m_;
    std::condition_variable cv_;
    bool ready_ = false;
    HWND runner_ = nullptr;
    std::unique_ptr<shell::AsyncLink> link_;
    std::unique_ptr<shell::MainWindow> main_;
};

std::wstring take(BSTR b) {
    std::wstring s = b ? std::wstring(b, ::SysStringLen(b)) : std::wstring();
    ::SysFreeString(b);
    return s;
}

struct El {
    com_ptr<IUIAutomationElement> el;
    std::wstring name, id;
    CONTROLTYPEID type = 0;
};

std::wstring wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }  // ASCII ids and titles

bool contains(const std::vector<std::wstring>& names, const std::wstring& prefix) {
    return std::any_of(names.begin(), names.end(), [&](const std::wstring& n) { return n.starts_with(prefix); });
}

// The window's UI Automation tree as a screen reader walks it, by automation id.
class Uia {
public:
    Uia() {
        ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ::CoCreateInstance(kCUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IUIAutomation), uia_.put_void());
    }
    ~Uia() {
        uia_ = {};
        ::CoUninitialize();
    }
    std::vector<El> elements(HWND hwnd) {
        std::vector<El> out;
        com_ptr<IUIAutomationElement> root;
        if (!uia_ || FAILED(uia_->ElementFromHandle(hwnd, root.put())) || !root) return out;
        com_ptr<IUIAutomationTreeWalker> w;
        uia_->get_ControlViewWalker(w.put());
        walk(w.get(), root.get(), out, 0);
        return out;
    }
    std::map<std::wstring, El> by_id(HWND hwnd) {
        std::map<std::wstring, El> m;
        for (auto& e : elements(hwnd))
            if (!e.id.empty()) m.emplace(e.id, e);
        return m;
    }
    // The names of the Thread list's rows, top to bottom.
    std::vector<std::wstring> rows(HWND hwnd) {
        std::vector<std::wstring> out;
        for (auto& e : elements(hwnd))
            if (e.id.starts_with(L"row-")) out.push_back(e.name);
        return out;
    }

private:
    void walk(IUIAutomationTreeWalker* w, IUIAutomationElement* e, std::vector<El>& out, int depth) {
        com_ptr<IUIAutomationElement> c;
        w->GetFirstChildElement(e, c.put());
        while (c) {
            El n;
            n.el = c;
            BSTR b = nullptr;
            c->get_CurrentName(&b);
            n.name = take(b);
            b = nullptr;
            c->get_CurrentAutomationId(&b);
            n.id = take(b);
            c->get_CurrentControlType(&n.type);
            out.push_back(n);
            if (depth < 16) walk(w, c.get(), out, depth + 1);
            com_ptr<IUIAutomationElement> next;
            w->GetNextSiblingElement(c.get(), next.put());
            c = next;
        }
    }
    com_ptr<IUIAutomation> uia_;
};

// The inbox with Threads and the registry the window calls, events forwarded to the window as the app does.
struct Fixture {
    explicit Fixture(std::function<void(Inbox&)> before_start = nullptr) {
        if (before_start) before_start(in);
        in.env.start();
        in.svc->register_rpc(rpc, RpcExposure::ui);
        // The runtime methods the composer uses, as client/app's agent service registers them.
        rpc.add(methods::runs_cancel, RpcExposure::ui, [this](const json& p) -> Result<json> {
            if (Status s = in.env.rt->cancel(jstr(p, "run_id")); !s) return s.error();
            return json{{"ok", true}};
        });
        rpc.add(methods::queue_remove, RpcExposure::ui, [this](const json& p) -> Result<json> {
            if (Status s = in.env.rt->remove_queued_message(jint(p, "id")); !s) return s.error();
            return json{{"ok", true}};
        });
        rpc.add(methods::queue_edit, RpcExposure::ui, [this](const json& p) -> Result<json> {
            if (Status s = in.env.rt->edit_queued_message(jint(p, "id"), jstr(p, "text")); !s) return s.error();
            return json{{"ok", true}};
        });
        rpc.add(methods::actions_resolve, RpcExposure::ui, [this](const json& p) -> Result<json> {
            const std::string d = jstr(p, "decision");
            ApprovalResolution res = d == "approve_edited" ? ApprovalResolution::approve_with(p.contains("args") ? p["args"] : json::object())
                                     : d == "reject"       ? ApprovalResolution::reject()
                                     : d == "respond"      ? ApprovalResolution::respond(jstr(p, "text"))
                                                           : ApprovalResolution::approve();
            if (Status s = in.env.rt->resolve_approval(jstr(p, "action_id"), res); !s) return s.error();
            return json{{"ok", true}};
        });
        rpc.add(methods::actions_answer, RpcExposure::ui, [this](const json& p) -> Result<json> {
            if (Status s = in.env.rt->answer_question(jstr(p, "action_id"), jstr(p, "answer")); !s) return s.error();
            return json{{"ok", true}};
        });
        rpc.add(methods::app_status, RpcExposure::ui, [](const json&) -> Result<json> {
            return json{{"version", {{"version", "0.1.0"}}},
                        {"auth", {{"state", "signed_in"}}},
                        {"control_plane", {{"configured", true}, {"connected", true}}},
                        {"background", {{"paused_until", 0}}},
                        {"storage", {{"read_only", false}, {"degraded", false}}}};
        });
    }
    // Work Details Visibility: the General setting that shows reasoning and tool cards in every Run.
    void show_work_details() { ASSERT_TRUE(in.svc->store().set_setting("ui.show_work_details", "true")); }
    long long now() const {
        return std::chrono::duration_cast<std::chrono::milliseconds>(in.env.clock.now().time_since_epoch()).count();
    }
    void attach(ShellThread& w) {
        in.on_emit = [&w](contract::WindowEvent ev, const json& d) { w.post([&w, ev, d] { w.main().emit(ev, d); }); };
    }
    ~Fixture() { in.on_emit = nullptr; }

    Inbox in;
    RpcRegistry rpc;
};

bool has(const std::map<std::wstring, El>& m, const std::wstring& id) { return m.count(id) > 0; }


// ---- queries of one element, on the window's thread

std::u16string composer_text(ShellThread& w) {
    std::u16string s;
    w.run([&] {
        if (auto* c = w.shell().thread().composer()) s = c->field().text();
    });
    return s;
}

std::u16string field_text(ShellThread& w, const std::string& id) {
    std::u16string out;
    w.with(id, [&](ui::Node& n) {
        out = static_cast<ui::TextField&>(n).text();
        return true;
    });
    return out;
}

std::u16string label_text(ShellThread& w, const std::string& id) {
    std::u16string out;
    w.with(id, [&](ui::Node& n) {
        out = static_cast<ui::Label&>(n).text();
        return true;
    });
    return out;
}

bool enabled(ShellThread& w, const std::string& id) {
    bool on = false;
    w.with(id, [&](ui::Node& n) {
        on = n.enabled;
        return true;
    });
    return on;
}

bool shown(ShellThread& w, const std::string& id) {
    bool on = false;
    w.with(id, [&](ui::Node& n) {
        on = n.visible;
        return true;
    });
    return on;
}

}  // namespace
