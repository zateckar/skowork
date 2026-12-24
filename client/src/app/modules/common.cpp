#include "app/modules/common.h"

#include "app/agent_service.h"
#include "base/strings.h"
#include "channel/control_channel.h"
#include "host/app_window.h"
#include "host/toast.h"
#include "host/workers.h"
#include "identity/token_manager.h"
#include "inbox/inbox_service.h"
#include "mail/mail_service.h"
#include "meeting/speech_installer.h"
#include "platform/win.h"
#include "policy/manager.h"
#include "storage/app_store.h"
#include "telemetry/service.h"

#include <shellapi.h>
#define SECURITY_WIN32
#include <security.h>

#include <algorithm>
#include <chrono>
#include <future>

namespace wb {

void ModuleContext::open_window(const std::string& route) const {
    MainThread::post([this, route] {
        if (const auto w = services.window.get()) w->open(route);
    });
}

void ModuleContext::toast(const std::string& title, const std::string& body, const std::string& route) const {
    MainThread::post([this, title, body, route] {
        if (const auto t = services.toasts.get()) t->show(ToastContent{title, body, route});
    });
}

std::shared_ptr<const policy::EffectivePolicy> ModuleContext::policy() const {
    const auto p = services.policy.get();
    return p ? p->current() : nullptr;
}

std::optional<json> ModuleContext::policy_value(const std::string& key) const {
    const auto p = policy();
    if (!p || !p->is_set(key)) return std::nullopt;
    const json* v = p->find(key);
    return v ? std::optional<json>(*v) : std::nullopt;
}

std::string ModuleContext::user_principal() const {
    const auto t = services.tokens.get();
    return t ? t->user_principal() : std::string{};
}

bool ModuleContext::connected() const {
    const auto c = services.channel.get();
    return c && c->connected();
}

std::string ModuleContext::ui_language() const {
    // From the store, not through the Inbox: the Inbox's own thread asks for the language (see service_slot.h).
    const auto store = services.store.get();
    const std::string chosen = store ? store->setting("ui.language").value_or("system") : "system";
    if (chosen != "system") return chosen;
    switch (PRIMARYLANGID(::GetUserDefaultUILanguage())) {
    case LANG_CZECH: return "cs";
    case LANG_GERMAN: return "de";
    default: return "en";
    }
}

Result<std::string> ModuleContext::new_thread(const std::string& title, const std::string& origin, const json& ref, bool unread) const {
    const auto agent = services.agent.get();
    const auto inbox = services.inbox.get();
    if (!agent || !inbox) return make_error("unavailable", "The agent is not running.");
    return wb::new_thread(agent->runtime(), *inbox, title, origin, ref, unread);
}

Result<std::string> new_thread(runtime::AgentRuntime& runtime, inbox::InboxService& inbox, const std::string& title,
                               const std::string& origin, const json& ref, bool unread) {
    auto t = runtime.create_thread(title);
    if (!t) return t.error();
    if (Status s = inbox.store().set_origin(*t, origin, ref); !s) {
        if (origin == "system") return s.error();
        log::warn(kAppLog, "the origin " + origin + " of a Thread was not stored: " + s.error().message);
    }
    if (unread) (void)inbox.store().set_unread(*t, true);
    inbox.thread_changed(*t);
    return *t;
}

void add_tools(ModuleContext& host, std::vector<runtime::ToolDef> tools, const std::string& what) {
    const auto agent = host.services.agent.get();
    if (!agent) return;
    for (auto& t : tools)
        if (Status s = agent->runtime().add_tool(std::move(t)); !s) log::warn(kAppLog, what + ": " + s.error().message);
}

std::optional<std::filesystem::path> crash_dir(const ModuleContext& host) {
    const auto t = host.services.telemetry.get();
    if (!t || !t->crash_reports_enabled()) return std::nullopt;
    return host.data().root() / "crashes";
}

void on_crash(const ModuleContext& host, const std::filesystem::path& dump, const std::string& process) {
    if (const auto t = host.services.telemetry.get()) return t->capture_crash(dump, process);
    std::error_code ec;
    std::filesystem::remove(dump, ec);
}

int local_offset_at(long long ms) {
    ULARGE_INTEGER u{};
    u.QuadPart = static_cast<unsigned long long>(ms + 11'644'473'600'000LL) * 10'000ULL;
    const FILETIME ft{u.LowPart, u.HighPart};
    SYSTEMTIME utc{}, local{};
    FILETIME lf{};
    if (!::FileTimeToSystemTime(&ft, &utc) || !::SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local) ||
        !::SystemTimeToFileTime(&local, &lf))
        return 0;
    ULARGE_INTEGER l{};
    l.LowPart = lf.dwLowDateTime;
    l.HighPart = lf.dwHighDateTime;
    return static_cast<int>((static_cast<long long>(l.QuadPart) - static_cast<long long>(u.QuadPart)) / 600'000'000LL);
}

agenda::Identity user_identity(const ModuleContext& host) {
    agenda::Identity me;
    const auto mail = host.services.mail.get();
    const std::string account = mail ? mail->account() : std::string{};
    const std::string upn = host.user_principal();
    for (const auto& a : {account, upn})
        if (a.find('@') != std::string::npos && std::find(me.emails.begin(), me.emails.end(), to_lower(a)) == me.emails.end())
            me.emails.push_back(to_lower(a));
    // The display name from the address (jana.novakova@ -> "jana novakova"); names are compared without accents.
    const std::string& src = !me.emails.empty() ? me.emails.front() : upn;
    std::string local = src.substr(0, src.find('@'));
    std::replace_if(local.begin(), local.end(), [](char c) { return c == '.' || c == '_' || c == '-'; }, ' ');
    if (local.find(' ') != std::string::npos) me.name = local;
    return me;
}

std::vector<std::string> user_display_names() {
    std::vector<std::string> out;
    wchar_t buf[256];
    ULONG n = 256;
    if (::GetUserNameExW(NameDisplay, buf, &n) && n > 0) {
        const std::string name = narrow(std::wstring(buf, n));
        out.push_back(name);
        if (const auto sp = name.find(' '); sp != std::string::npos && name.find(' ', sp + 1) == std::string::npos)
            out.push_back(name.substr(sp + 1) + " " + name.substr(0, sp));
    }
    return out;
}

std::filesystem::path active_speech_path(const std::filesystem::path& data_root) {
    auto dir = meeting::active_speech_dir(data_root);
    return dir ? *dir : std::filesystem::path{};
}

Result<json> transcribe(const ModuleContext& host, json params) {
    const auto workers = host.services.workers.get();
    if (!workers) return make_error("unavailable", "no worker host");
    params["speech_dir"] = narrow(active_speech_path(host.data().root()).wstring());
    return workers->call(WorkerRole::stt, "stt.transcribe", params);
}

Result<std::string> ask_model(const ModuleContext& host, model::ChatRequest request) {
    const auto model = host.services.model.get();
    if (!model) return make_error("unavailable", "the model is not available");
    auto r = model->chat(request, {});
    if (!r.ok()) return make_error(r.failure().code, r.failure().message);
    return r.value().text;
}

Status open_in_shell(const std::string& target, const wchar_t* verb) {
    const auto r = reinterpret_cast<INT_PTR>(::ShellExecuteW(nullptr, verb, widen(target).c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (r <= 32) return make_error("open_failed", "Windows could not open " + target + ".");
    return {};
}

Result<json> on_main_thread(std::function<json()> fn, const std::string& what) {
    auto done = std::make_shared<std::promise<json>>();
    auto fut = done->get_future();
    MainThread::post([fn = std::move(fn), done] { done->set_value(fn()); });
    if (fut.wait_for(std::chrono::seconds(10)) != std::future_status::ready) return make_error("timeout", what);
    return fut.get();
}

}  // namespace wb
