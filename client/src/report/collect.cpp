#include "report/collect.h"

#include "base/strings.h"

#include <cstdio>
#include <ctime>

namespace wb::report {
namespace {

std::tm local_tm(long long ms) {
    const std::time_t t = static_cast<std::time_t>(ms / 1000);
    std::tm out{};
#ifdef _WIN32
    localtime_s(&out, &t);
#else
    localtime_r(&t, &out);
#endif
    return out;
}

long long ms_of(std::tm t) {
    t.tm_isdst = -1;
    return static_cast<long long>(std::mktime(&t)) * 1000;
}

}  // namespace

std::string local_minute(long long ms) {
    const std::tm lt = local_tm(ms);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min);
    return buf;
}

DayWindow day_window(long long now_ms, const Settings& settings) {
    DayWindow w;
    std::tm day = local_tm(now_ms);
    day.tm_hour = day.tm_min = day.tm_sec = 0;
    w.day_start = ms_of(day);
    day.tm_mday += 1;
    w.day_end = ms_of(day);
    w.soon_until = w.day_end;
    std::tm d2 = local_tm(now_ms);
    d2.tm_hour = d2.tm_min = d2.tm_sec = 0;
    for (int found = 0, step = 0; found < 2 && step < 14; ++step) {
        d2.tm_mday += 1;
        d2.tm_isdst = -1;
        (void)std::mktime(&d2);  // normalises the date and tm_wday
        std::tm next = d2;
        next.tm_mday += 1;
        if (settings.days[static_cast<size_t>(d2.tm_wday)]) {
            ++found;
            w.soon_until = ms_of(next);
        }
    }
    return w;
}

Digest collect_digest(const CollectSources& src, long long since, long long now) {
    Digest d;
    d.since = since ? local_minute(since) : std::string{};
    const DayWindow w = day_window(now, src.settings);
    const std::string me = to_lower(src.user_address);
    if (src.events)
        for (const auto& e : src.events(w.day_start, w.day_end)) {
            if (e.cancelled) continue;
            DigestEvent x;
            x.id = e.id;
            x.start = local_minute(e.start_at);
            x.end = local_minute(e.end_at);
            x.busy_only = e.withheld || e.masked;
            if (!x.busy_only) {
                x.subject = e.subject;
                x.location = e.location;
                x.organizer = e.organizer_name.empty() ? e.organizer_address : e.organizer_name;
                x.online = e.online;
                x.all_day = e.all_day;
            }
            d.events.push_back(std::move(x));
        }
    if (src.mail)
        for (const auto& m : src.mail(since)) {
            if (m.withheld || m.is_draft || m.own_folder || (!me.empty() && to_lower(m.from_address) == me)) continue;
            if (d.mail.size() >= kMaxItemsPerList) break;
            bool to_user = false;
            for (const auto& a : m.to)
                if (!me.empty() && to_lower(a) == me) to_user = true;
            d.mail.push_back({m.id, m.subject, m.from_name.empty() ? m.from_address : m.from_name + " <" + m.from_address + ">",
                              local_minute(m.received_at), m.body.empty() ? m.preview : m.body, m.is_read, m.has_attachments, to_user});
        }
    if (src.chats)
        for (const auto& m : src.chats(since, now - 14LL * 86'400'000, kMaxItemsPerList))
            d.chats.push_back({m.conversation_id, m.message_id, m.conversation, m.sender, local_minute(m.at_ms), m.text,
                               m.mentions_me || m.conversation_type == "chat"});
    if (src.agenda) {
        const json l = src.agenda();
        for (const auto& it : l.value("items", json::array())) {
            const long long due = jint(it, "due_at"), created = jint(it, "created_at");
            const bool overdue = due > 0 && due < now;
            const bool soon = due > 0 && due < w.soon_until;
            const bool fresh = created >= since;
            if (!overdue && !soon && !fresh) continue;
            d.agenda.push_back({jstr(it, "id"), jstr(it, "title"), due ? local_minute(due) : std::string{}, overdue, fresh, jbool(it, "prepared")});
        }
    }
    if (src.triage) {
        // improve-triage-results D3: information items since the last report and the open action items.
        TriageDigest t = src.triage();
        for (auto& x : t.info) {
            x.thread_id.clear();  // an information item opens no Thread from the report
            d.triage_info.push_back(std::move(x));
        }
        d.triage_action = std::move(t.action);
    }
    return d;
}

}  // namespace wb::report
