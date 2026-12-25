#include "mail/com_outlook_session.h"

#include "base/encoding.h"
#include "base/strings.h"
#include "base/time.h"
#include "platform/com.h"
#include "platform/log.h"
#include "platform/win.h"

#include <objbase.h>
#include <oleauto.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <atomic>
#include <future>
#include <map>
#include <mutex>
#include <set>
#include <thread>

namespace wb::mail::outlook {
namespace {

constexpr char kLog[] = "outlook";
constexpr auto kCallLimit = std::chrono::seconds(60);
constexpr size_t kMaxBody = 1 << 20;
constexpr int kMaxFolders = 300;
constexpr long kRowBatch = 250;  // rows per Table.GetArray call: each call is short, so Outlook stays responsive

// Outlook object model constants (OlDefaultFolders, OlItemType, OlMeetingResponse, OlObjectClass).
enum : int {
    olFolderDeletedItems = 3, olFolderOutbox = 4, olFolderSentMail = 5, olFolderInbox = 6, olFolderCalendar = 9,
    olFolderDrafts = 16, olFolderJunk = 23,
    olMailItem = 0, olAppointmentItem = 1,
    olMeetingTentative = 2, olMeetingAccepted = 3, olMeetingDeclined = 4,
    olTo = 1, olCC = 2, olBCC = 3, olRequired = 1, olOptional = 2, olResource = 3,
    olMeeting = 1, olMailClass = 43, olAppointmentClass = 26,
};

constexpr const wchar_t* kLabelSchema = L"http://schemas.microsoft.com/mapi/string/{00020386-0000-0000-C000-000000000046}/msip_labels";
constexpr const wchar_t* kSmtpSchema = L"http://schemas.microsoft.com/mapi/proptag/0x39FE001F";
constexpr const char* kConversationColumn = "http://schemas.microsoft.com/mapi/proptag/0x30130102";  // PR_CONVERSATION_ID
constexpr const wchar_t* kTeamsUrlSchema = L"http://schemas.microsoft.com/mapi/string/{00020329-0000-0000-C000-000000000046}/SkypeTeamsMeetingUrl";

// MAPI_E_NOT_FOUND, as Outlook reports an unknown EntryID.
constexpr HRESULT kNotFound = static_cast<HRESULT>(0x8004010FL);

struct ComError {
    HRESULT hr;
    std::string what;
};

bool busy(HRESULT hr) { return hr == RPC_E_CALL_REJECTED || hr == RPC_E_SERVERCALL_RETRYLATER; }
bool gone(HRESULT hr) {
    return hr == RPC_E_DISCONNECTED || hr == HRESULT_FROM_WIN32(RPC_S_SERVER_UNAVAILABLE) || hr == HRESULT_FROM_WIN32(RPC_S_CALL_FAILED) ||
           hr == CO_E_OBJNOTCONNECTED;
}

Error to_error(const ComError& e) {
    char hex[16];
    std::snprintf(hex, sizeof hex, "0x%08lX", static_cast<unsigned long>(e.hr));
    const std::string detail = e.what + " (" + hex + ")";
    if (busy(e.hr)) return make_error("throttled", "Outlook is busy (a dialog may be open): " + detail);
    if (gone(e.hr)) return make_error("offline", "Outlook is not running: " + detail);
    // MAPI network error, and a provider failing in cached mode while offline: transient, not a bad request.
    if (e.hr == static_cast<HRESULT>(0x80040115) || e.hr == static_cast<HRESULT>(0x8004011D))
        return make_error("offline", "Outlook cannot reach the mail server: " + detail);
    if (e.hr == E_ABORT || e.hr == E_ACCESSDENIED) return make_error("access_denied", "Outlook refused the request: " + detail);
    if (e.hr == kNotFound) return make_error("not_found", "ErrorItemNotFound: " + detail);
    return make_error("bad_request", "Outlook: " + detail);
}

// ---- VARIANT and IDispatch helpers ----

struct Var {
    VARIANT v;
    Var() { VariantInit(&v); }
    ~Var() { VariantClear(&v); }
    Var(const Var&) = delete;
    Var& operator=(const Var&) = delete;
    Var(Var&& o) noexcept {
        v = o.v;
        VariantInit(&o.v);
    }
};

class Disp {
public:
    Disp() = default;
    explicit Disp(IDispatch* p, bool add_ref = false) : p_(p) {
        if (p_ && add_ref) p_->AddRef();
    }
    ~Disp() {
        if (p_) p_->Release();
    }
    Disp(const Disp& o) : p_(o.p_) {
        if (p_) p_->AddRef();
    }
    Disp& operator=(Disp o) {
        std::swap(p_, o.p_);
        return *this;
    }
    explicit operator bool() const { return p_ != nullptr; }
    IDispatch* get() const { return p_; }

    Var invoke(const wchar_t* name, WORD flags, std::vector<VARIANT> args = {}) const {
        const auto clear_args = [&] {
            for (auto& a : args) VariantClear(&a);  // the arguments own their BSTRs and references
        };
        if (!p_) {
            clear_args();
            throw ComError{E_POINTER, "no object for " + narrow(name)};
        }
        DISPID id = 0;
        LPOLESTR n = const_cast<LPOLESTR>(name);
        HRESULT hr = p_->GetIDsOfNames(IID_NULL, &n, 1, LOCALE_USER_DEFAULT, &id);
        if (FAILED(hr)) {
            clear_args();
            throw ComError{hr, "no member " + narrow(name)};
        }
        std::reverse(args.begin(), args.end());  // IDispatch takes arguments right to left
        DISPPARAMS dp{};
        dp.cArgs = static_cast<UINT>(args.size());
        dp.rgvarg = args.empty() ? nullptr : args.data();
        DISPID put = DISPID_PROPERTYPUT;
        if (flags & DISPATCH_PROPERTYPUT) {
            dp.cNamedArgs = 1;
            dp.rgdispidNamedArgs = &put;
        }
        Var out;
        EXCEPINFO ei{};
        hr = p_->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, flags, &dp, (flags & DISPATCH_PROPERTYPUT) ? nullptr : &out.v, &ei, nullptr);
        std::string desc;
        if (hr == DISP_E_EXCEPTION) {
            if (ei.bstrDescription) desc = narrow(ei.bstrDescription);
            hr = ei.scode ? ei.scode : E_FAIL;
        }
        if (ei.bstrSource) SysFreeString(ei.bstrSource);
        if (ei.bstrDescription) SysFreeString(ei.bstrDescription);
        if (ei.bstrHelpFile) SysFreeString(ei.bstrHelpFile);
        for (auto& a : args) VariantClear(&a);
        if (FAILED(hr)) throw ComError{hr, narrow(name) + (desc.empty() ? "" : ": " + desc)};
        return out;
    }

    Var get_(const wchar_t* name, std::vector<VARIANT> args = {}) const { return invoke(name, DISPATCH_PROPERTYGET | DISPATCH_METHOD, std::move(args)); }
    Var call(const wchar_t* name, std::vector<VARIANT> args = {}) const { return invoke(name, DISPATCH_METHOD, std::move(args)); }
    void put(const wchar_t* name, VARIANT value) const { invoke(name, DISPATCH_PROPERTYPUT, {value}); }

    Disp obj(const wchar_t* name, std::vector<VARIANT> args = {}) const { return as_disp(get_(name, std::move(args))); }
    std::string str(const wchar_t* name) const { return as_str(get_(name)); }
    long num(const wchar_t* name) const { return as_long(get_(name)); }
    bool flag(const wchar_t* name) const { return as_long(get_(name)) != 0; }
    double date(const wchar_t* name) const { return as_date(get_(name)); }

    // A property that may be missing on this item class: the fallback instead of an error.
    std::string try_str(const wchar_t* name) const {
        try {
            return str(name);
        } catch (const ComError& e) {
            if (gone(e.hr) || busy(e.hr)) throw;
            return {};
        }
    }

    static Disp as_disp(Var v) {
        if (v.v.vt == VT_DISPATCH && v.v.pdispVal) return Disp(v.v.pdispVal, true);
        if (v.v.vt == VT_UNKNOWN && v.v.punkVal) {
            IDispatch* d = nullptr;
            if (SUCCEEDED(v.v.punkVal->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&d)))) return Disp(d);
        }
        return Disp();
    }
    static std::string as_str(const Var& v) {
        if (v.v.vt == VT_BSTR) return v.v.bstrVal ? narrow(v.v.bstrVal) : std::string{};
        Var c;
        if (v.v.vt == VT_EMPTY || v.v.vt == VT_NULL) return {};
        if (FAILED(VariantChangeType(&c.v, const_cast<VARIANT*>(&v.v), 0, VT_BSTR)) || !c.v.bstrVal) return {};
        return narrow(c.v.bstrVal);
    }
    static long as_long(const Var& v) {
        if (v.v.vt == VT_I4) return v.v.lVal;
        if (v.v.vt == VT_BOOL) return v.v.boolVal ? 1 : 0;
        Var c;
        if (FAILED(VariantChangeType(&c.v, const_cast<VARIANT*>(&v.v), 0, VT_I4))) return 0;
        return c.v.lVal;
    }
    static double as_date(const Var& v) {
        if (v.v.vt == VT_DATE) return v.v.date;
        Var c;
        if (FAILED(VariantChangeType(&c.v, const_cast<VARIANT*>(&v.v), 0, VT_DATE))) return 0;
        return c.v.date;
    }

private:
    IDispatch* p_ = nullptr;
};

VARIANT vstr(const std::string& s) {
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_BSTR;
    v.bstrVal = SysAllocString(widen(s).c_str());
    return v;
}
VARIANT vint(long n) {
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_I4;
    v.lVal = n;
    return v;
}
VARIANT vbool(bool b) {
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_BOOL;
    v.boolVal = b ? VARIANT_TRUE : VARIANT_FALSE;
    return v;
}
VARIANT vdate(double d) {
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_DATE;
    v.date = d;
    return v;
}

// ---- time: OLE DATE (local or UTC wall clock) <-> unix ms ----

constexpr double kOleEpochToUnixDays = 25569.0;  // 1970-01-01 as an OLE date

long long wall_to_ms(double d) { return static_cast<long long>((d - kOleEpochToUnixDays) * 86'400'000.0 + (d >= 0 ? 0.5 : -0.5)); }
double ms_to_wall(long long ms) { return static_cast<double>(ms) / 86'400'000.0 + kOleEpochToUnixDays; }

// Local wall-clock DATE to UTC unix ms with the rules in force at that moment (DST correct).
long long local_to_utc_ms(double local) {
    if (local == 0) return 0;
    SYSTEMTIME lt{}, ut{};
    if (!VariantTimeToSystemTime(local, &lt)) return 0;
    DYNAMIC_TIME_ZONE_INFORMATION tz{};
    GetDynamicTimeZoneInformation(&tz);
    if (!TzSpecificLocalTimeToSystemTimeEx(&tz, &lt, &ut)) return wall_to_ms(local);
    double u = 0;
    SystemTimeToVariantTime(&ut, &u);
    return wall_to_ms(u);
}

double utc_ms_to_local(long long ms) {
    SYSTEMTIME ut{}, lt{};
    if (!VariantTimeToSystemTime(ms_to_wall(ms), &ut)) return 0;
    DYNAMIC_TIME_ZONE_INFORMATION tz{};
    GetDynamicTimeZoneInformation(&tz);
    if (!SystemTimeToTzSpecificLocalTimeEx(&tz, &ut, &lt)) return ms_to_wall(ms);
    double l = 0;
    SystemTimeToVariantTime(&lt, &l);
    return l;
}

// A local date for Jet Restrict filters, in the user's locale (design D2: Outlook parses filter dates in that locale),
// to the minute: Outlook does not parse a time with seconds in every locale (in cs-CZ "10.11.2026 10:51:16" matches
// nothing, "10.11.2026 10:51" works). `round_up` rounds to the next minute, for upper bounds.
std::string jet_date(double local, bool round_up = false) {
    SYSTEMTIME t{};
    if (!VariantTimeToSystemTime(local, &t)) return {};
    const bool partial = t.wSecond != 0 || t.wMilliseconds != 0;
    t.wSecond = 0;
    t.wMilliseconds = 0;
    if (round_up && partial) {
        double v = 0;
        SystemTimeToVariantTime(&t, &v);
        VariantTimeToSystemTime(v + 1.0 / 1440.0 + 1e-9, &t);
        t.wSecond = 0;
        t.wMilliseconds = 0;
    }
    wchar_t d[80], h[80];
    if (!GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &t, nullptr, d, 80, nullptr) ||
        !GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &t, nullptr, h, 80))
        return {};
    return narrow(std::wstring(d) + L" " + h);
}

// A Jet string literal: in double quotes, an inner double quote doubled (a subject may hold apostrophes).
std::string jet_quote(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) out += c == '"' ? std::string("\"\"") : std::string(1, c);
    return out + "\"";
}

// A binary table cell (VT_ARRAY | VT_UI1) as upper-case hex, the form EntryID properties have.
std::string hex_of_bytes(const VARIANT& v) {
    if (v.vt != (VT_ARRAY | VT_UI1) || !v.parray) return {};
    LONG lo = 0, hi = -1;
    SafeArrayGetLBound(v.parray, 1, &lo);
    SafeArrayGetUBound(v.parray, 1, &hi);
    void* data = nullptr;
    if (hi < lo || FAILED(SafeArrayAccessData(v.parray, &data))) return {};
    std::string out = hex_encode(static_cast<const std::uint8_t*>(data), static_cast<size_t>(hi - lo + 1), true);
    SafeArrayUnaccessData(v.parray);
    return out;
}

std::string local_stamp(double local) {
    SYSTEMTIME t{};
    VariantTimeToSystemTime(local, &t);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%04u%02u%02uT%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute);
    return buf;
}

std::optional<double> parse_stamp(const std::string& s) {
    if (s.size() != 13 || s[8] != 'T') return std::nullopt;
    SYSTEMTIME t{};
    try {
        t.wYear = static_cast<WORD>(std::stoi(s.substr(0, 4)));
        t.wMonth = static_cast<WORD>(std::stoi(s.substr(4, 2)));
        t.wDay = static_cast<WORD>(std::stoi(s.substr(6, 2)));
        t.wHour = static_cast<WORD>(std::stoi(s.substr(9, 2)));
        t.wMinute = static_cast<WORD>(std::stoi(s.substr(11, 2)));
    } catch (...) {
        return std::nullopt;
    }
    double d = 0;
    if (!SystemTimeToVariantTime(&t, &d)) return std::nullopt;
    return d;
}

// The rows of a folder's table with the given columns, read in batches with GetArray (fix: a row at a time took five calls
// into Outlook per message, about 100,000 calls and 37 s for 21,000 rows in a quiet cycle, and Outlook, which answers on
// its window thread, froze). No item is opened.
using RowCell = std::function<Var(LONG)>;
void each_row(const Disp& folder, const std::string& filter, const std::vector<const char*>& columns, const std::function<void(const RowCell&)>& row) {
    Disp table = filter.empty() ? folder.obj(L"GetTable") : folder.obj(L"GetTable", {vstr(filter)});
    Disp cols = table.obj(L"Columns");
    cols.call(L"RemoveAll");
    for (const char* c : columns) cols.call(L"Add", {vstr(c)});
    while (!table.flag(L"EndOfTable")) {
        Var batch = table.call(L"GetArray", {vint(kRowBatch)});
        SAFEARRAY* sa = (batch.v.vt & VT_ARRAY) ? ((batch.v.vt & VT_BYREF) ? *batch.v.pparray : batch.v.parray) : nullptr;
        if (!sa || SafeArrayGetDim(sa) != 2) break;
        LONG r0 = 0, r1 = -1, c0 = 0, c1 = -1;
        SafeArrayGetLBound(sa, 1, &r0);
        SafeArrayGetUBound(sa, 1, &r1);
        SafeArrayGetLBound(sa, 2, &c0);
        SafeArrayGetUBound(sa, 2, &c1);
        if (r1 < r0 || c1 - c0 + 1 < static_cast<LONG>(columns.size())) break;
        for (LONG i = r0; i <= r1; ++i)
            row([&](LONG col) {
                Var v;
                LONG at[2] = {i, c0 + col};  // (row, column), measured on Outlook 16
                SafeArrayGetElement(sa, at, &v.v);
                return v;
            });
    }
}

// A binary column as Outlook writes such ids: upper-case hex. Empty when the value is not binary.
std::string hex_id(const Var& v) {
    if (v.v.vt != (VT_ARRAY | VT_UI1) || !v.v.parray || SafeArrayGetDim(v.v.parray) != 1) return {};
    LONG lo = 0, hi = -1;
    unsigned char* data = nullptr;
    SafeArrayGetLBound(v.v.parray, 1, &lo);
    SafeArrayGetUBound(v.v.parray, 1, &hi);
    if (hi < lo || FAILED(SafeArrayAccessData(v.v.parray, reinterpret_cast<void**>(&data)))) return {};
    std::string out;
    for (LONG i = 0; i <= hi - lo; ++i) {
        out += "0123456789ABCDEF"[data[i] >> 4];
        out += "0123456789ABCDEF"[data[i] & 15];
    }
    SafeArrayUnaccessData(v.v.parray);
    return out;
}

std::string quote_dasl(const std::string& s) {
    std::string out;
    for (const char c : s) {
        if (c == '\'') out += "''";
        else if (c == '%' || c == '[' || c == '_') continue;  // LIKE wildcards are dropped, not escaped
        else out += c;
    }
    return out;
}

std::vector<std::string> split_categories(const std::string& s) {
    std::vector<std::string> out;
    for (auto part : split(s, s.find(';') != std::string::npos ? ';' : ',')) {
        part = trim(part);
        if (!part.empty()) out.push_back(part);
    }
    return out;
}

std::string content_type_of(const std::string& name) {
    const std::string n = to_lower(name);
    const auto ends = [&](const char* s) { return ends_with(n, s); };
    if (ends(".pdf")) return "application/pdf";
    if (ends(".docx")) return "application/vnd.openxmlformats-officedocument.wordprocessingml.document";
    if (ends(".xlsx")) return "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet";
    if (ends(".pptx")) return "application/vnd.openxmlformats-officedocument.presentationml.presentation";
    if (ends(".txt") || ends(".csv") || ends(".md")) return "text/plain";
    if (ends(".png")) return "image/png";
    if (ends(".jpg") || ends(".jpeg")) return "image/jpeg";
    return "application/octet-stream";
}

std::string teams_link_in(const std::string& body) {
    const auto p = body.find("https://teams.microsoft.com/l/meetup-join/");
    if (p == std::string::npos) return {};
    size_t e = p;
    while (e < body.size() && !std::isspace(static_cast<unsigned char>(body[e])) && body[e] != '>' && body[e] != '"') ++e;
    return body.substr(p, e - p);
}

}  // namespace

bool outlook_installed() {
    CLSID clsid;
    return SUCCEEDED(CLSIDFromProgID(L"Outlook.Application", &clsid));
}

// ---- the STA worker ----

struct ComOutlookSession::Impl {
    std::function<bool()> may_start;
    std::mutex mx;
    std::condition_variable cv;
    std::deque<std::function<void()>> queue;
    bool stopping = false;
    bool finished = false;  // the worker left its loop and released its COM objects
    std::thread worker;
    // Worker-thread state.
    Disp app, ns;

    explicit Impl(std::function<bool()> start) : may_start(std::move(start)) {
        worker = std::thread([this] { loop(); });
    }
    // Only after stop() returned true: the worker is gone, nothing touches this state any more.
    ~Impl() {
        if (worker.joinable()) worker.join();
    }

    // Drops queued calls and waits up to `wait` for the running one. False: a call is stuck inside Outlook, and the
    // caller must leak this Impl (the worker still uses it, and COM objects are released only on their own thread).
    bool stop(std::chrono::milliseconds wait) {
        std::unique_lock lock(mx);
        stopping = true;
        queue.clear();  // a dropped call's promise breaks; nobody waits on it once the session is being destroyed
        cv.notify_all();
        return cv.wait_for(lock, wait, [this] { return finished; });
    }

    void loop() {
        {
            const com_init com(COINIT_APARTMENTTHREADED);
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            while (true) {
                std::function<void()> job;
                {
                    std::unique_lock lock(mx);
                    cv.wait(lock, [this] { return stopping || !queue.empty(); });
                    if (stopping) break;
                    job = std::move(queue.front());
                    queue.pop_front();
                }
                job();
            }
            ns = Disp();
            app = Disp();
        }
        const std::lock_guard lock(mx);
        finished = true;
        cv.notify_all();
    }

    // Attaches to Outlook on the worker thread.
    void attach() {
        if (app && ns) return;
        CLSID clsid;
        HRESULT hr = CLSIDFromProgID(L"Outlook.Application", &clsid);
        if (FAILED(hr)) throw ComError{hr, "classic Outlook is not installed"};
        IUnknown* unk = nullptr;
        hr = GetActiveObject(clsid, nullptr, &unk);
        if (FAILED(hr) || !unk) {
            if (!(may_start && may_start())) throw ComError{HRESULT_FROM_WIN32(RPC_S_SERVER_UNAVAILABLE), "Outlook is not running"};
            hr = CoCreateInstance(clsid, nullptr, CLSCTX_LOCAL_SERVER, IID_IUnknown, reinterpret_cast<void**>(&unk));
            if (FAILED(hr) || !unk) throw ComError{FAILED(hr) ? hr : E_FAIL, "Outlook could not be started"};
        }
        IDispatch* d = nullptr;
        hr = unk->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&d));
        unk->Release();
        if (FAILED(hr)) throw ComError{hr, "Outlook has no automation interface"};
        app = Disp(d);
        ns = app.obj(L"GetNamespace", {vstr("MAPI")});
        log::info(kLog, "attached to Outlook");
    }

    // `repeatable`: the call has no side effect, so "Outlook busy" may run it again from the start. A call that creates,
    // sends, moves or deletes is never re-run: a dialog after Send would otherwise send twice.
    enum CallState : int { kQueued = 0, kRunning = 1, kAbandoned = 2 };

    // What state() answers while the worker is busy: the worker is in a call, and whether the last call reached
    // Outlook. Probing then would wait behind the running call (a full calendar read takes tens of seconds), and the
    // Calendar page and Settings asked on the UI thread, which froze the window during a sync.
    std::atomic<int> working{0};
    std::atomic<bool> last_ok{false};

    template <typename T>
    Result<T> run(std::function<T()> fn, bool repeatable = true) {
        auto promise = std::make_shared<std::promise<Result<T>>>();
        auto future = promise->get_future();
        // queued -> running when the worker starts it; queued -> abandoned when the caller stops waiting first. An
        // abandoned call never runs (a mail reported as not sent must not go out later).
        auto state = std::make_shared<std::atomic<int>>(kQueued);
        {
            const std::lock_guard lock(mx);
            if (stopping) return make_error("offline", "Outlook session is closing");
            // The job holds the only promise: dropping it at stop breaks the caller's future at once.
            queue.push_back([this, fn = std::move(fn), promise = std::move(promise), state, repeatable]() mutable {
                int expected = kQueued;
                if (!state->compare_exchange_strong(expected, kRunning)) return;
                ++working;
                struct Done {
                    std::atomic<int>& w;
                    ~Done() { --w; }
                } done{working};
                long long delay = 1000;
                for (int attempt = 1;; ++attempt) {
                    try {
                        attach();
                        last_ok = true;
                        promise->set_value(Result<T>(fn()));
                        return;
                    } catch (const ComError& e) {
                        if (gone(e.hr)) {
                            ns = Disp();
                            app = Disp();
                            last_ok = false;
                        }
                        if (busy(e.hr) && repeatable && attempt < 5) {
                            log::info(kLog, "Outlook is busy; retrying in " + std::to_string(delay) + " ms");
                            // Woken by stop(), so closing the session does not wait out the backoff.
                            std::unique_lock wait_lock(mx);
                            if (cv.wait_for(wait_lock, std::chrono::milliseconds(delay), [this] { return stopping; })) {
                                promise->set_value(Result<T>(make_error("offline", "Outlook session is closing")));
                                return;
                            }
                            delay = std::min<long long>(delay * 2, 30'000);
                            continue;
                        }
                        promise->set_value(Result<T>(to_error(e)));
                        return;
                    } catch (const std::exception& ex) {
                        promise->set_value(Result<T>(make_error("bad_request", std::string("Outlook: ") + ex.what())));
                        return;
                    }
                }
            });
        }
        cv.notify_all();
        if (future.wait_for(kCallLimit) != std::future_status::ready) {
            int expected = kQueued;
            if (state->compare_exchange_strong(expected, kAbandoned) || repeatable)
                return make_error("offline", "Outlook did not answer within 60 seconds");
            if (future.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {  // finished just now
                try {
                    return future.get();
                } catch (const std::future_error&) {
                    return make_error("offline", "Outlook session is closing");
                }
            }
            // Started but not finished: it may still take effect, so it must not be repeated blindly.
            return make_error("unknown_outcome",
                              "Outlook did not finish within 60 seconds; the action may still take effect. Check Outlook before repeating it.");
        }
        try {
            return future.get();
        } catch (const std::future_error&) {  // dropped at stop
            return make_error("offline", "Outlook session is closing");
        }
    }

    Status run_status(std::function<void()> fn, bool repeatable = true) {
        auto r = run<bool>(
            [fn = std::move(fn)] {
                fn();
                return true;
            },
            repeatable);
        if (!r) return r.error();
        return {};
    }

    // ---- worker-thread helpers ----

    Disp item(const std::string& id) {
        try {
            return ns.obj(L"GetItemFromID", {vstr(id)});
        } catch (const ComError& e) {
            // Only "no such item" means gone: a network or store error must not make the sync drop the message.
            constexpr HRESULT kMapiNotFound = static_cast<HRESULT>(0x8004010F), kMapiInvalidEntryId = static_cast<HRESULT>(0x80040107);
            if (e.hr == kMapiNotFound || e.hr == kMapiInvalidEntryId || e.hr == E_INVALIDARG || e.hr == kNotFound)
                throw ComError{kNotFound, "no item with that id"};
            throw;
        }
    }

    // The SMTP address of a recipient. The recipient's own PR_SMTP_ADDRESS is read first (about 2 ms); resolving the
    // Exchange address entry through the directory costs about 30 ms per person, which made a calendar with large
    // meetings (2,000 attendees over two weeks) exceed the 60 s call limit. Directory results are cached per Exchange
    // address for the session.
    std::string smtp_of_recipient(const Disp& r) {
        try {
            Disp pa = r.obj(L"PropertyAccessor");
            const std::string a = Disp::as_str(pa.call(L"GetProperty", {vstr(narrow(kSmtpSchema))}));
            if (!a.empty()) return a;
        } catch (const ComError& e) {
            if (gone(e.hr) || busy(e.hr)) throw;
        }
        const std::string key = r.try_str(L"Address");
        if (!key.empty())
            if (const auto it = smtp_cache.find(key); it != smtp_cache.end()) return it->second;
        std::string a;
        try {
            a = smtp_of_entry(r.obj(L"AddressEntry"));
        } catch (const ComError& e) {
            if (gone(e.hr) || busy(e.hr)) throw;
        }
        if (!key.empty() && smtp_cache.size() < 20'000) smtp_cache[key] = a;
        return a;
    }
    std::map<std::string, std::string> smtp_cache;  // Exchange address -> SMTP, from the directory

    std::string smtp_of_entry(const Disp& entry) {
        if (!entry) return {};
        if (to_upper_ascii(entry.try_str(L"Type")) == "EX") {
            const std::string key = entry.try_str(L"Address");
            if (!key.empty())
                if (const auto it = smtp_cache.find(key); it != smtp_cache.end() && !it->second.empty()) return it->second;
            std::string found = smtp_of_exchange_entry(entry);
            if (!key.empty() && !found.empty() && smtp_cache.size() < 20'000) smtp_cache[key] = found;
            if (!found.empty()) return found;
        }
        return entry.try_str(L"Address");
    }

    std::string smtp_of_exchange_entry(const Disp& entry) {
        {
            try {
                if (Disp u = entry.obj(L"GetExchangeUser")) {
                    const std::string a = u.str(L"PrimarySmtpAddress");
                    if (!a.empty()) return a;
                }
            } catch (const ComError& e) {
                if (gone(e.hr) || busy(e.hr)) throw;
            }
            try {
                Disp pa = entry.obj(L"PropertyAccessor");
                const std::string a = Disp::as_str(pa.call(L"GetProperty", {vstr(narrow(kSmtpSchema))}));
                if (!a.empty()) return a;
            } catch (const ComError& e) {
                if (gone(e.hr) || busy(e.hr)) throw;
            }
        }
        return {};
    }

    static std::string to_upper_ascii(std::string s) {
        for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return s;
    }

    std::string named_prop(const Disp& it, const wchar_t* schema) {
        try {
            Disp pa = it.obj(L"PropertyAccessor");
            return Disp::as_str(pa.call(L"GetProperty", {vstr(narrow(schema))}));
        } catch (const ComError& e) {
            if (gone(e.hr) || busy(e.hr)) throw;
            return {};  // the item has no such property
        }
    }

    OlAddress sender_of(const Disp& it) {
        OlAddress a;
        a.name = it.try_str(L"SenderName");
        const std::string type = to_upper_ascii(it.try_str(L"SenderEmailType"));
        if (type == "SMTP") a.address = it.try_str(L"SenderEmailAddress");
        if (a.address.empty()) {
            try {
                a.address = smtp_of_entry(it.obj(L"Sender"));
            } catch (const ComError& e) {
                if (gone(e.hr) || busy(e.hr)) throw;
            }
        }
        if (a.address.empty()) a.address = it.try_str(L"SenderEmailAddress");
        return a;
    }

    std::vector<OlRecipient> recipients_of(const Disp& it, bool meeting) {
        std::vector<OlRecipient> out;
        // Reports (non-delivery), posts and other non-mail items in a mail folder have no recipients.
        Disp rs;
        long n = 0;
        try {
            rs = it.obj(L"Recipients");
            n = rs.num(L"Count");
        } catch (const ComError& e) {
            if (gone(e.hr) || busy(e.hr)) throw;
            return out;
        }
        for (long i = 1; i <= n && i <= 500; ++i) {
            Disp r = rs.obj(L"Item", {vint(i)});
            OlRecipient x;
            x.who.name = r.try_str(L"Name");
            x.who.address = smtp_of_recipient(r);
            if (x.who.address.empty()) x.who.address = r.try_str(L"Address");
            const long t = r.num(L"Type");
            if (meeting) {
                x.type = t == olOptional ? "optional" : t == olResource ? "resource" : "required";
                switch (r.num(L"MeetingResponseStatus")) {
                    case 1: x.response = "organizer"; break;
                    case 2: x.response = "tentativelyAccepted"; break;
                    case 3: x.response = "accepted"; break;
                    case 4: x.response = "declined"; break;
                    case 5: x.response = "notResponded"; break;
                    default: x.response = "none";
                }
            } else {
                x.type = t == olCC ? "cc" : t == olBCC ? "bcc" : "to";
            }
            out.push_back(std::move(x));
        }
        return out;
    }

    OlMessage to_message(const Disp& it) {
        OlMessage m;
        m.id = it.str(L"EntryID");
        try {
            m.folder_id = it.obj(L"Parent").str(L"EntryID");
        } catch (const ComError& e) {
            if (gone(e.hr) || busy(e.hr)) throw;
        }
        m.conversation_id = it.try_str(L"ConversationID");
        m.subject = it.try_str(L"Subject");
        m.body = it.try_str(L"Body");
        if (m.body.size() > kMaxBody) m.body = utf8_truncate(m.body, kMaxBody);
        double received = 0;
        try {
            received = it.date(L"ReceivedTime");
        } catch (const ComError& e) {
            if (gone(e.hr) || busy(e.hr)) throw;
        }
        // Drafts have no received time; Outlook's "no date" is 1 January 4501 (OLE date 949998).
        if (received <= 0 || received >= 949998) received = it.date(L"CreationTime");
        m.received = local_to_utc_ms(received);
        m.modified = local_to_utc_ms(it.date(L"LastModificationTime"));
        m.from = sender_of(it);
        m.recipients = recipients_of(it, false);
        try {
            m.has_attachments = it.obj(L"Attachments").num(L"Count") > 0;
        } catch (const ComError& e) {
            if (gone(e.hr) || busy(e.hr)) throw;
        }
        try {
            m.is_read = !it.flag(L"UnRead");
        } catch (const ComError& e) {
            if (gone(e.hr) || busy(e.hr)) throw;
        }
        try {
            m.is_draft = !it.flag(L"Sent");
        } catch (const ComError& e) {
            if (gone(e.hr) || busy(e.hr)) throw;
        }
        m.categories = split_categories(it.try_str(L"Categories"));
        m.msip_labels = named_prop(it, kLabelSchema);
        return m;
    }

    // Attendees of a series' plain occurrences, by series EntryID, while one events() call runs: every occurrence of a
    // series has the master's attendees, and reading them for each of hundreds of occurrences exceeded the call limit.
    std::map<std::string, std::vector<OlRecipient>>* series_attendees = nullptr;

    OlEvent to_event(const Disp& it) {
        OlEvent e;
        const std::string entry = it.str(L"EntryID");
        const double start_local = it.date(L"Start");
        const long recurrence_state = it.num(L"RecurrenceState");  // 0 none, 1 master, 2 occurrence, 3 exception
        if (recurrence_state != 0) {
            e.series_id = entry;
            e.id = occurrence_id(entry, local_stamp(start_local));
        } else {
            e.id = entry;
        }
        e.global_id = it.try_str(L"GlobalAppointmentID");
        e.start = wall_to_ms(it.date(L"StartUTC"));
        e.end = wall_to_ms(it.date(L"EndUTC"));
        e.modified = local_to_utc_ms(it.date(L"LastModificationTime"));
        e.all_day = it.flag(L"AllDayEvent");
        const long status = it.num(L"MeetingStatus");  // 0 non-meeting, 1 meeting, 3 received, 5 cancelled, 7 received+cancelled
        e.is_meeting = status != 0;
        e.is_organizer = status == 0 || status == 1 || status == 5;
        e.cancelled = status == 5 || status == 7;
        e.subject = it.try_str(L"Subject");
        e.body = it.try_str(L"Body");
        if (e.body.size() > kMaxBody) e.body = utf8_truncate(e.body, kMaxBody);
        e.location = it.try_str(L"Location");
        e.organizer.name = it.try_str(L"Organizer");
        try {
            e.organizer.address = smtp_of_entry(it.obj(L"GetOrganizer"));
        } catch (const ComError& err) {
            if (gone(err.hr) || busy(err.hr)) throw;
        }
        if (e.is_meeting) {
            if (series_attendees && recurrence_state == 2) {  // an occurrence, not an exception
                auto [pos, fresh] = series_attendees->try_emplace(entry);
                if (fresh) pos->second = recipients_of(it, true);
                e.attendees = pos->second;
            } else {
                e.attendees = recipients_of(it, true);
            }
        }
        switch (it.num(L"ResponseStatus")) {
            case 1: e.response = "organizer"; break;
            case 2: e.response = "tentativelyAccepted"; break;
            case 3: e.response = "accepted"; break;
            case 4: e.response = "declined"; break;
            case 5: e.response = "notResponded"; break;
            default: e.response = "none";
        }
        switch (it.num(L"BusyStatus")) {
            case 0: e.show_as = "free"; break;
            case 1: e.show_as = "tentative"; break;
            case 3: e.show_as = "oof"; break;
            case 4: e.show_as = "workingElsewhere"; break;
            default: e.show_as = "busy";
        }
        switch (it.num(L"Sensitivity")) {
            case 1: e.sensitivity = "personal"; break;
            case 2: e.sensitivity = "private"; break;
            case 3: e.sensitivity = "confidential"; break;
            default: e.sensitivity = "normal";
        }
        e.categories = split_categories(it.try_str(L"Categories"));
        e.msip_labels = named_prop(it, kLabelSchema);
        e.online_url = named_prop(it, kTeamsUrlSchema);
        if (e.online_url.empty()) e.online_url = teams_link_in(e.body);
        return e;
    }

    Disp default_folder(int which) { return ns.obj(L"GetDefaultFolder", {vint(which)}); }

    void set_recipients(const Disp& it, const std::optional<std::vector<std::string>>& to, const std::optional<std::vector<std::string>>& cc,
                        long to_type, long cc_type) {
        if (!to && !cc) return;
        Disp rs = it.obj(L"Recipients");
        for (long i = rs.num(L"Count"); i >= 1; --i) {
            const long t = rs.obj(L"Item", {vint(i)}).num(L"Type");
            if ((to && t == to_type) || (cc && t == cc_type)) rs.call(L"Remove", {vint(i)});
        }
        const auto add = [&](const std::vector<std::string>& list, long type) {
            for (const auto& a : list) {
                Disp r = rs.obj(L"Add", {vstr(a)});
                r.put(L"Type", vint(type));
            }
        };
        if (to) add(*to, to_type);
        if (cc) add(*cc, cc_type);
        rs.call(L"ResolveAll");
    }

    void apply(const Disp& it, const DraftPatch& p) {
        if (p.subject) it.put(L"Subject", vstr(*p.subject));
        if (p.body) it.put(L"Body", vstr(*p.body));
        set_recipients(it, p.to, p.cc, olTo, olCC);
    }

    std::vector<OlFolder> list_folders() {
        std::vector<OlFolder> out;
        std::map<std::string, std::string> known;
        const std::pair<int, const char*> wk[] = {{olFolderInbox, "inbox"},     {olFolderSentMail, "sentitems"}, {olFolderDrafts, "drafts"},
                                                  {olFolderOutbox, "outbox"},   {olFolderDeletedItems, "deleteditems"},
                                                  {olFolderJunk, "junkemail"}};
        for (const auto& [n, name] : wk) {
            try {
                known[default_folder(n).str(L"EntryID")] = name;
            } catch (const ComError& e) {
                if (gone(e.hr) || busy(e.hr)) throw;
            }
        }
        Disp root = default_folder(olFolderInbox).obj(L"Parent");
        std::vector<std::pair<Disp, int>> stack{{root, 0}};
        while (!stack.empty() && static_cast<int>(out.size()) < kMaxFolders) {
            auto [f, depth] = stack.back();
            stack.pop_back();
            Disp subs = f.obj(L"Folders");
            const long n = subs.num(L"Count");
            for (long i = 1; i <= n; ++i) {
                Disp s = subs.obj(L"Item", {vint(i)});
                if (s.num(L"DefaultItemType") != olMailItem) continue;  // calendars, contacts, tasks, notes
                OlFolder of;
                of.id = s.str(L"EntryID");
                of.name = s.str(L"Name");
                if (const auto it = known.find(of.id); it != known.end()) of.well_known = it->second;
                else if (iequals(of.name, "Archive")) of.well_known = "archive";
                out.push_back(of);
                if (depth < 4) stack.push_back({s, depth + 1});
            }
        }
        return out;
    }
};

ComOutlookSession::ComOutlookSession(std::function<bool()> may_start) : impl_(std::make_unique<Impl>(std::move(may_start))) {}
ComOutlookSession::~ComOutlookSession() {
    // A call stuck inside Outlook cannot be interrupted: its worker keeps the Impl, which is then left to it on purpose.
    if (!impl_->stop(std::chrono::seconds(5))) {
        log::warn(kLog, "an Outlook call did not finish; leaving its thread");
        (void)impl_.release();
    }
}

std::string ComOutlookSession::state() {
    {
        bool queued = false;
        {
            const std::lock_guard lock(impl_->mx);
            queued = !impl_->queue.empty();
        }
        if (impl_->working.load() > 0 || queued) return impl_->last_ok.load() ? "running" : "busy";
    }
    auto r = impl_->run<bool>([] { return true; });
    if (r) return "running";
    return r.error().code == "throttled" ? "busy" : "not_running";
}

Result<OlAddress> ComOutlookSession::me() {
    return impl_->run<OlAddress>([s = impl_.get()] {
        auto& I = *s;
        OlAddress a;
        Disp user = I.ns.obj(L"CurrentUser");
        a.name = user.try_str(L"Name");
        try {
            a.address = I.smtp_of_entry(user.obj(L"AddressEntry"));
        } catch (const ComError& e) {
            if (gone(e.hr) || busy(e.hr)) throw;
        }
        if (a.address.empty() || a.address.find('@') == std::string::npos) {
            Disp accounts = I.ns.obj(L"Accounts");
            const long n = accounts.num(L"Count");
            for (long i = 1; i <= n; ++i) {
                const std::string smtp = accounts.obj(L"Item", {vint(i)}).try_str(L"SmtpAddress");
                if (!smtp.empty()) {
                    a.address = smtp;
                    break;
                }
            }
        }
        return a;
    });
}

Result<std::vector<OlFolder>> ComOutlookSession::folders() {
    return impl_->run<std::vector<OlFolder>>([s = impl_.get()] { return s->list_folders(); });
}

Result<std::vector<OlRow>> ComOutlookSession::rows(const std::string& folder_id, long long received_since) {
    return impl_->run<std::vector<OlRow>>([s = impl_.get(), folder_id, received_since] {
        auto& I = *s;
        Disp folder = I.ns.obj(L"GetFolderFromID", {vstr(folder_id)});
        // The table reads a whole folder without opening items (design D2).
        const std::string filter = received_since > 0 ? "[ReceivedTime] >= '" + jet_date(utc_ms_to_local(received_since)) + "'" : std::string{};
        std::vector<OlRow> out;
        each_row(folder, filter, {"EntryID", "LastModificationTime", "ReceivedTime"}, [&](const RowCell& cell) {
            OlRow r;
            r.id = Disp::as_str(cell(0));
            r.modified = local_to_utc_ms(Disp::as_date(cell(1)));
            r.received = local_to_utc_ms(Disp::as_date(cell(2)));
            if (r.id.empty()) return;
            if (received_since > 0 && r.received > 0 && r.received < received_since) return;  // the locale filter, checked in UTC
            out.push_back(std::move(r));
        });
        return out;
    });
}

Result<std::string> ComOutlookSession::folder_stamp(const std::string& folder_id) {
    return impl_->run<std::string>([s = impl_.get(), folder_id] {
        Disp items = s->ns.obj(L"GetFolderFromID", {vstr(folder_id)}).obj(L"Items");
        const long n = items.num(L"Count");
        long long newest = 0;
        if (n > 0) {
            items.call(L"Sort", {vstr("[LastModificationTime]"), vbool(true)});
            if (Disp first = items.obj(L"GetFirst")) newest = local_to_utc_ms(first.date(L"LastModificationTime"));
        }
        return std::to_string(n) + "/" + std::to_string(newest);
    });
}

Result<OlMessage> ComOutlookSession::message(const std::string& id) {
    return impl_->run<OlMessage>([s = impl_.get(), id] { return s->to_message(s->item(id)); });
}

std::vector<std::string> search_filters(const MessageQuery& q, bool indexed) {
    std::string cheap, words;
    const auto add = [&cheap](const std::string& c) { cheap += (cheap.empty() ? "" : " AND ") + c; };
    if (q.since) add("\"urn:schemas:httpmail:datereceived\" >= '" + jet_date(utc_ms_to_local(q.since)) + "'");
    if (q.until) add("\"urn:schemas:httpmail:datereceived\" < '" + jet_date(utc_ms_to_local(q.until), true) + "'");
    if (q.attachments_only) add("\"urn:schemas:httpmail:hasattachment\" = 1");
    // The index holds words: a text of punctuation only is looked for in the messages.
    indexed = indexed && std::any_of(q.text.begin(), q.text.end(), [](unsigned char c) { return c >= 0x80 || std::isalnum(c); });
    if (!q.text.empty()) {
        std::string value;
        if (indexed) {
            for (const char c : q.text) value += c == '\'' ? std::string("''") : std::string(1, c);
            value = " ci_startswith '" + value + "'";
        } else {
            value = " LIKE '%" + quote_dasl(q.text) + "%'";
        }
        for (const char* field : {"subject", "textdescription", "fromname"})
            words += (words.empty() ? "(" : " OR ") + ("\"urn:schemas:httpmail:" + std::string(field) + "\"") + value;
        words += ")";
    }
    if (indexed && !cheap.empty()) return {"@SQL=" + cheap + " AND " + words};
    std::vector<std::string> out;
    if (!cheap.empty()) out.push_back("@SQL=" + cheap);
    if (!words.empty()) out.push_back("@SQL=" + words);
    return out;
}

Result<std::vector<OlMessage>> ComOutlookSession::find(const MessageQuery& q) {
    return impl_->run<std::vector<OlMessage>>([s = impl_.get(), q] {
        auto& I = *s;
        std::vector<Disp> folders;
        if (!q.folder_id.empty()) {
            folders.push_back(I.ns.obj(L"GetFolderFromID", {vstr(q.folder_id)}));
        } else if (!q.conversation_id.empty()) {
            folders.push_back(I.default_folder(olFolderInbox));
            folders.push_back(I.default_folder(olFolderSentMail));
        } else {
            for (const auto& f : I.list_folders())
                if (f.well_known != "deleteditems" && f.well_known != "junkemail" && f.well_known != "outbox")
                    folders.push_back(I.ns.obj(L"GetFolderFromID", {vstr(f.id)}));
        }
        // Mail Search On Local Outlook (fix-mail-search-and-run-order D1). A store that does not say is searched the slow way.
        bool indexed = false;
        if (!q.text.empty()) {
            try {
                indexed = I.ns.obj(L"DefaultStore").flag(L"IsInstantSearchEnabled");
            } catch (const ComError& e) {
                if (gone(e.hr) || busy(e.hr)) throw;
            }
        }
        const auto matches = [&q](const Disp& folder, bool by_index) {
            Disp found = folder.obj(L"Items");
            for (const auto& f : search_filters(q, by_index)) found = found.obj(L"Restrict", {vstr(f)});
            found.call(L"Sort", {vstr("[ReceivedTime]"), vbool(true)});  // the matches only, not the whole folder
            return found;
        };
        // Up to `limit` newest matches from each folder, read as (time, id) only; then only the newest `limit` overall
        // are opened as messages (opening an item reads its recipients and body: far slower).
        std::vector<std::pair<double, std::string>> hits;
        for (const auto& f : folders) {
            if (!q.conversation_id.empty()) {  // Conversation Lookup On Local Outlook: Outlook has no filter for the id
                each_row(f, {}, {"EntryID", "ReceivedTime", kConversationColumn}, [&](const RowCell& cell) {
                    if (iequals(hex_id(cell(2)), q.conversation_id)) hits.emplace_back(Disp::as_date(cell(1)), Disp::as_str(cell(0)));
                });
                continue;
            }
            Disp found;
            try {
                found = matches(f, indexed);
            } catch (const ComError& e) {
                if (!indexed || gone(e.hr) || busy(e.hr)) throw;
                log::warn("outlook", "the search index refused a search; reading the messages instead");
                indexed = false;
                found = matches(f, false);
            }
            Disp it = found.obj(L"GetFirst");
            for (size_t taken = 0; it && taken < q.limit; ++taken) {
                double received = 0;
                try {
                    received = it.date(L"ReceivedTime");
                } catch (const ComError& e) {
                    if (gone(e.hr) || busy(e.hr)) throw;
                }
                // As to_message dates it: a draft's "no date" (4501) is its creation time.
                if (received <= 0 || received >= 949998) {
                    try {
                        received = it.date(L"CreationTime");
                    } catch (const ComError& e) {
                        if (gone(e.hr) || busy(e.hr)) throw;
                    }
                }
                hits.emplace_back(received, it.str(L"EntryID"));
                it = found.obj(L"GetNext");
            }
        }
        std::sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        if (hits.size() > q.limit) hits.resize(q.limit);
        std::vector<OlMessage> out;
        for (const auto& h : hits) {
            try {
                out.push_back(I.to_message(I.item(h.second)));
            } catch (const ComError& e) {
                if (gone(e.hr) || busy(e.hr)) throw;  // an item that went away meanwhile is left out
            }
        }
        return out;
    });
}

Result<std::vector<OlAttachment>> ComOutlookSession::attachments(const std::string& message_id) {
    return impl_->run<std::vector<OlAttachment>>([s = impl_.get(), message_id] {
        Disp atts = s->item(message_id).obj(L"Attachments");
        std::vector<OlAttachment> out;
        const long n = atts.num(L"Count");
        for (long i = 1; i <= n; ++i) {
            Disp a = atts.obj(L"Item", {vint(i)});
            OlAttachment x;
            x.name = a.try_str(L"FileName");
            if (x.name.empty()) x.name = a.try_str(L"DisplayName");
            x.id = std::to_string(i);
            x.size = a.num(L"Size");
            x.content_type = content_type_of(x.name);
            out.push_back(std::move(x));
        }
        return out;
    });
}

Result<std::string> ComOutlookSession::attachment_bytes(const std::string& message_id, const std::string& attachment_id) {
    return impl_->run<std::string>([s = impl_.get(), message_id, attachment_id] {
        Disp atts = s->item(message_id).obj(L"Attachments");
        const long index = std::stol(attachment_id);
        if (index < 1 || index > atts.num(L"Count")) throw ComError{kNotFound, "no such attachment"};
        Disp a = atts.obj(L"Item", {vint(index)});
        wchar_t dir[MAX_PATH];
        GetTempPathW(MAX_PATH, dir);
        wchar_t file[MAX_PATH];
        GetTempFileNameW(dir, L"skw", 0, file);
        try {
            a.call(L"SaveAsFile", {vstr(narrow(file))});
        } catch (...) {
            DeleteFileW(file);
            throw;
        }
        std::ifstream in(std::filesystem::path(file), std::ios::binary);
        std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        in.close();
        DeleteFileW(file);
        return data;
    });
}

Result<OlMessage> ComOutlookSession::create_reply(const std::string& id, const std::string& kind, const std::string& comment) {
    return impl_->run<OlMessage>([s = impl_.get(), id, kind, comment] {
        auto& I = *s;
        Disp src = I.item(id);
        Disp r = src.obj(kind == "reply_all" ? L"ReplyAll" : kind == "forward" ? L"Forward" : L"Reply");
        if (!comment.empty()) r.put(L"Body", vstr(comment + "\r\n\r\n" + r.str(L"Body")));
        r.call(L"Save");
        return I.to_message(r);
    }, false);
}

Result<OlMessage> ComOutlookSession::create_draft(const DraftPatch& p) {
    return impl_->run<OlMessage>([s = impl_.get(), p] {
        auto& I = *s;
        Disp m = I.app.obj(L"CreateItem", {vint(olMailItem)});
        I.apply(m, p);
        m.call(L"Save");
        return I.to_message(m);
    }, false);
}

Result<OlMessage> ComOutlookSession::update_draft(const std::string& id, const DraftPatch& p) {
    return impl_->run<OlMessage>([s = impl_.get(), id, p] {
        auto& I = *s;
        Disp m = I.item(id);
        I.apply(m, p);
        m.call(L"Save");
        return I.to_message(m);
    });
}

Status ComOutlookSession::send(const std::string& draft_id) {
    return impl_->run_status([s = impl_.get(), draft_id] { s->item(draft_id).call(L"Send"); }, false);
}

Status ComOutlookSession::send_new(const DraftPatch& p) {
    return impl_->run_status([s = impl_.get(), p] {
        auto& I = *s;
        Disp m = I.app.obj(L"CreateItem", {vint(olMailItem)});
        I.apply(m, p);
        m.call(L"Send");
    }, false);
}

Result<OlMessage> ComOutlookSession::move(const std::string& id, const std::string& folder_id) {
    return impl_->run<OlMessage>([s = impl_.get(), id, folder_id] {
        auto& I = *s;
        Disp dest = I.ns.obj(L"GetFolderFromID", {vstr(folder_id)});
        Disp moved = I.item(id).obj(L"Move", {[&] {
                                         VARIANT v;
                                         VariantInit(&v);
                                         v.vt = VT_DISPATCH;
                                         v.pdispVal = dest.get();
                                         dest.get()->AddRef();
                                         return v;
                                     }()});
        return I.to_message(moved);
    }, false);
}

Status ComOutlookSession::remove(const std::string& id) {
    return impl_->run_status([s = impl_.get(), id] { s->item(id).call(L"Delete"); }, false);
}

Result<std::vector<OlEvent>> ComOutlookSession::events(long long from, long long to, size_t limit) {
    return impl_->run<std::vector<OlEvent>>([s = impl_.get(), from, to, limit] {
        auto& I = *s;
        Disp items = I.default_folder(olFolderCalendar).obj(L"Items");
        // Recurrences are expanded only on a sorted collection with IncludeRecurrences set before Restrict.
        items.call(L"Sort", {vstr("[Start]")});
        items.put(L"IncludeRecurrences", vbool(true));
        const std::string filter = "[Start] < '" + jet_date(utc_ms_to_local(to), true) + "' AND [End] > '" + jet_date(utc_ms_to_local(from)) + "'";
        Disp found = items.obj(L"Restrict", {vstr(filter)});
        std::vector<OlEvent> out;
        std::map<std::string, std::vector<OlRecipient>> attendees;
        I.series_attendees = &attendees;
        struct Reset {
            Impl& i;
            ~Reset() { i.series_attendees = nullptr; }
        } reset{I};
        Disp it = found.obj(L"GetFirst");
        while (it && out.size() < limit) {
            if (it.num(L"Class") == olAppointmentClass) {
                OlEvent e = I.to_event(it);
                if (e.end > from && e.start < to) out.push_back(std::move(e));
            }
            it = found.obj(L"GetNext");
        }
        return out;
    });
}

// Two cheap calls instead of reading a year of occurrences (fix: re-reading the whole calendar window every sync cycle
// kept Outlook's UI thread busy for a minute and a half every few minutes, and Outlook froze). Editing an occurrence
// changes its series master, and a removal changes the count.
Result<std::string> ComOutlookSession::calendar_stamp() {
    return impl_->run<std::string>([s = impl_.get()] {
        Disp items = s->default_folder(olFolderCalendar).obj(L"Items");
        const long n = items.num(L"Count");
        long long newest = 0;
        if (n > 0) {
            items.call(L"Sort", {vstr("[LastModificationTime]"), vbool(true)});
            if (Disp first = items.obj(L"GetFirst")) newest = local_to_utc_ms(first.date(L"LastModificationTime"));
        }
        return std::to_string(n) + "/" + std::to_string(newest);
    });
}

// The calendar folder table, series not expanded (design D3, Changed calendar: 1,678 items in 34 ms). The EntryID
// column of a table is the short-term id, so the long-term one, which items and occurrences report, is read instead.
Result<std::vector<OlRow>> ComOutlookSession::calendar_items() {
    return impl_->run<std::vector<OlRow>>([s = impl_.get()] {
        Disp table = s->default_folder(olFolderCalendar).obj(L"GetTable");
        Disp cols = table.obj(L"Columns");
        cols.call(L"RemoveAll");
        cols.call(L"Add", {vstr("http://schemas.microsoft.com/mapi/proptag/0x66700102")});  // PR_LONGTERM_ENTRYID_FROM_TABLE
        cols.call(L"Add", {vstr("LastModificationTime")});
        std::vector<OlRow> out;
        while (!table.flag(L"EndOfTable")) {
            Var batch = table.call(L"GetArray", {vint(kRowBatch)});
            SAFEARRAY* sa = (batch.v.vt & VT_ARRAY) ? ((batch.v.vt & VT_BYREF) ? *batch.v.pparray : batch.v.parray) : nullptr;
            if (!sa || SafeArrayGetDim(sa) != 2) break;
            LONG r0 = 0, r1 = -1, c0 = 0, c1 = -1;
            SafeArrayGetLBound(sa, 1, &r0);
            SafeArrayGetUBound(sa, 1, &r1);
            SafeArrayGetLBound(sa, 2, &c0);
            SafeArrayGetUBound(sa, 2, &c1);
            if (r1 < r0 || c1 - c0 < 1) break;
            for (LONG i = r0; i <= r1; ++i) {
                Var id, modified;
                LONG at[2] = {i, c0};
                SafeArrayGetElement(sa, at, &id.v);
                at[1] = c0 + 1;
                SafeArrayGetElement(sa, at, &modified.v);
                OlRow r;
                r.id = hex_of_bytes(id.v);
                r.modified = local_to_utc_ms(Disp::as_date(modified));
                if (!r.id.empty()) out.push_back(std::move(r));
            }
        }
        return out;
    });
}

// One item's events in the window. A series is read with the window restriction narrowed to its normalized subject,
// keeping the occurrences that carry its EntryID; its exceptions come from the recurrence pattern, since one may have
// its own subject. Exceptions far from the window are not opened.
Result<std::vector<OlEvent>> ComOutlookSession::item_events(const std::string& entry_id, long long from, long long to) {
    return impl_->run<std::vector<OlEvent>>([s = impl_.get(), entry_id, from, to] {
        auto& I = *s;
        Disp item = I.item(entry_id);
        std::vector<OlEvent> out;
        std::set<std::string> seen;
        const auto keep = [&](OlEvent e) {
            if (e.end > from && e.start < to && seen.insert(e.id).second) out.push_back(std::move(e));
        };
        if (item.num(L"Class") != olAppointmentClass) return out;
        if (!item.flag(L"IsRecurring")) {
            keep(I.to_event(item));
            return out;
        }
        std::map<std::string, std::vector<OlRecipient>> attendees;
        I.series_attendees = &attendees;
        struct Reset {
            Impl& i;
            ~Reset() { i.series_attendees = nullptr; }
        } reset{I};
        Disp items = I.default_folder(olFolderCalendar).obj(L"Items");
        items.call(L"Sort", {vstr("[Start]")});
        items.put(L"IncludeRecurrences", vbool(true));
        // Jet's [Subject] compares the normalized subject, without a prefix such as "Canceled: " (measured: the full
        // subject of a cancelled series matched none of its occurrences).
        std::string subject = I.named_prop(item, L"http://schemas.microsoft.com/mapi/proptag/0x0E1D001F");  // PR_NORMALIZED_SUBJECT
        if (subject.empty()) subject = item.try_str(L"Subject");
        const std::string filter = "[Start] < '" + jet_date(utc_ms_to_local(to), true) + "' AND [End] > '" + jet_date(utc_ms_to_local(from)) +
                                   "' AND [Subject] = " + jet_quote(subject);
        Disp found = items.obj(L"Restrict", {vstr(filter)});
        for (Disp it = found.obj(L"GetFirst"); it; it = found.obj(L"GetNext"))
            if (it.num(L"Class") == olAppointmentClass && it.str(L"EntryID") == entry_id) keep(I.to_event(it));
        constexpr long long kMargin = 31LL * 86'400'000;  // an exception moves at most this far from its original date
        Disp exceptions = item.obj(L"GetRecurrencePattern").obj(L"Exceptions");
        const long n = exceptions.num(L"Count");
        for (long i = 1; i <= n; ++i) {
            Disp x = exceptions.obj(L"Item", {vint(i)});
            if (x.flag(L"Deleted")) continue;
            const long long original = local_to_utc_ms(x.date(L"OriginalDate"));
            if (original < from - kMargin || original > to + kMargin) continue;
            if (Disp a = x.obj(L"AppointmentItem")) keep(I.to_event(a));
        }
        return out;
    });
}

Result<OlEvent> ComOutlookSession::event(const std::string& id) {
    return impl_->run<OlEvent>([s = impl_.get(), id] {
        auto& I = *s;
        if (const auto occ = split_occurrence_id(id)) {
            const auto at = parse_stamp(occ->second);
            if (!at) throw ComError{kNotFound, "malformed occurrence id"};
            Disp pattern = I.item(occ->first).obj(L"GetRecurrencePattern");
            return I.to_event(pattern.obj(L"GetOccurrence", {vdate(*at)}));
        }
        return I.to_event(I.item(id));
    });
}

Result<OlEvent> ComOutlookSession::save_event(const std::string& id, const EventPatch& p) {
    return impl_->run<OlEvent>([s = impl_.get(), id, p] {
        auto& I = *s;
        Disp e;
        if (id.empty()) {
            e = I.app.obj(L"CreateItem", {vint(olAppointmentItem)});
        } else if (const auto occ = split_occurrence_id(id)) {
            const auto at = parse_stamp(occ->second);
            if (!at) throw ComError{kNotFound, "malformed occurrence id"};
            e = I.item(occ->first).obj(L"GetRecurrencePattern").obj(L"GetOccurrence", {vdate(*at)});
        } else {
            e = I.item(id);
        }
        if (p.subject) e.put(L"Subject", vstr(*p.subject));
        if (p.body) e.put(L"Body", vstr(*p.body));
        if (p.location) e.put(L"Location", vstr(*p.location));
        if (p.start) e.put(L"StartUTC", vdate(ms_to_wall(*p.start)));
        if (p.end) e.put(L"EndUTC", vdate(ms_to_wall(*p.end)));
        const bool attendees = (p.required && !p.required->empty()) || (p.optional && !p.optional->empty());
        if (p.required || p.optional) {
            if (attendees) e.put(L"MeetingStatus", vint(olMeeting));
            I.set_recipients(e, p.required, p.optional, olRequired, olOptional);
        }
        e.call(L"Save");
        // A meeting sends its invitations or updates (calendar.create is risk class external).
        if (e.num(L"MeetingStatus") == olMeeting) e.call(L"Send");
        return I.to_event(e);
    }, false);
}

Status ComOutlookSession::respond(const std::string& id, const std::string& response, const std::string& comment) {
    return impl_->run_status([s = impl_.get(), id, response, comment] {
        auto& I = *s;
        Disp e;
        if (const auto occ = split_occurrence_id(id)) {
            const auto at = parse_stamp(occ->second);
            if (!at) throw ComError{kNotFound, "malformed occurrence id"};
            e = I.item(occ->first).obj(L"GetRecurrencePattern").obj(L"GetOccurrence", {vdate(*at)});
        } else {
            e = I.item(id);
        }
        const long r = response == "accept" ? olMeetingAccepted : response == "tentative" ? olMeetingTentative : olMeetingDeclined;
        Disp reply = e.obj(L"Respond", {vint(r), vbool(true), vbool(false)});
        if (reply) {
            if (!comment.empty()) reply.put(L"Body", vstr(comment));
            reply.call(L"Send");
        }
    }, false);
}

Result<std::string> ComOutlookSession::free_busy(const std::string& address, long long from, int interval_minutes, int slots) {
    return impl_->run<std::string>([s = impl_.get(), address, from, interval_minutes, slots] {
        auto& I = *s;
        Disp r = I.ns.obj(L"CreateRecipient", {vstr(address)});
        if (!r.call(L"Resolve").v.boolVal) throw ComError{kNotFound, "the address could not be resolved"};
        const double local = utc_ms_to_local(from);
        const double day = static_cast<double>(static_cast<long long>(local));  // FreeBusy starts at midnight of that day
        const std::string all = Disp::as_str(r.call(L"FreeBusy", {vdate(day), vint(interval_minutes), vbool(true)}));
        const long long offset = static_cast<long long>((local - day) * 1440.0 / interval_minutes + 0.5);
        std::string out;
        for (int i = 0; i < slots; ++i) {
            const size_t k = static_cast<size_t>(offset + i);
            out += k < all.size() ? all[k] : '2';  // no published data is not free time
        }
        return out;
    });
}

Status ComOutlookSession::display(const std::string& id) {
    return impl_->run_status([s = impl_.get(), id] {
        // An occurrence id is "<series EntryID>.<start stamp>": the occurrence opens from the series' pattern.
        if (const auto occ = split_occurrence_id(id)) {
            const auto at = parse_stamp(occ->second);
            if (!at) throw ComError{kNotFound, "malformed occurrence id"};
            s->item(occ->first).obj(L"GetRecurrencePattern").obj(L"GetOccurrence", {vdate(*at)}).call(L"Display", {vbool(false)});
            return;
        }
        s->item(id).call(L"Display", {vbool(false)});
    });
}

}  // namespace wb::mail::outlook
