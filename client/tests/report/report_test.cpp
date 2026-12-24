// client/daily-report (add-local-outlook-and-teams task 5.2): settings, the schedule with the late start, the digest caps,
// and the service with a scripted host (no Thread or Run is started for real).
#include "report/collect.h"
#include "report/daily_report.h"

#include <gtest/gtest.h>

#include <ctime>
#include <map>

using namespace wb;
using namespace wb::report;

namespace {

LocalTime at(int day, int wday, int hour, int minute = 0) { return LocalTime{2026, 11, day, wday, hour, minute}; }

}  // namespace

TEST(DailyReportCore, Settings) {
    Settings s;
    EXPECT_FALSE(s.enabled);
    std::string why;
    EXPECT_TRUE(apply_patch(s, {{"enabled", true}, {"time", "07:30"}, {"days", {1, 2, 3}}}, &why)) << why;
    EXPECT_EQ(s.hour, 7);
    EXPECT_EQ(s.minute, 30);
    EXPECT_FALSE(s.days[5]);
    EXPECT_FALSE(apply_patch(s, {{"time", "25:00"}}, &why));
    EXPECT_FALSE(apply_patch(s, {{"days", {9}}}, &why));
    EXPECT_EQ(s.hour, 7);  // a rejected patch changes nothing
    const Settings back = parse_settings(settings_json(s));
    EXPECT_EQ(back.days, s.days);
    EXPECT_TRUE(back.enabled);
}

TEST(DailyReportCore, Schedule) {
    Settings s;
    s.enabled = true;
    EXPECT_FALSE(report_due(s, at(23, 1, 7, 59), ""));           // Monday before 08:00
    EXPECT_TRUE(report_due(s, at(23, 1, 8, 0), ""));             // at 08:00
    EXPECT_TRUE(report_due(s, at(23, 1, 9, 30), "2026-11-20"));  // started late on Monday
    EXPECT_FALSE(report_due(s, at(23, 1, 9, 30), "2026-11-23")); // already written today
    EXPECT_FALSE(report_due(s, at(23, 1, 18, 5), ""));           // after 18:00 nothing is written
    {
        Settings evening = s;
        evening.hour = 18;
        evening.minute = 30;
        EXPECT_TRUE(report_due(evening, at(23, 1, 18, 30), ""));   // an evening time still fires
        EXPECT_FALSE(report_due(evening, at(23, 1, 19, 45), ""));  // but does not catch up for long
    }
    EXPECT_FALSE(report_due(s, at(21, 6, 9, 0), ""));            // Saturday
    s.enabled = false;
    EXPECT_FALSE(report_due(s, at(23, 1, 9, 0), ""));
}

TEST(DailyReportCore, DigestStaysWithinItsBudget) {
    Digest d;
    d.date = "2026-11-23";
    d.events.push_back({"E1", "Steering", "09:00", "10:00", "Room 4", "Petra", false, true, false});
    d.events.push_back({"E2", "secret", "11:00", "12:00", "", "", true, false, false});
    for (int i = 0; i < 200; ++i) {
        d.mail.push_back({"M" + std::to_string(i), "Subject " + std::to_string(i), "a@b.c", "2026-11-22T10:00:00Z", std::string(2000, 'x')});
        d.chats.push_back({"C", "T" + std::to_string(i), "Falcon", "Petra", "2026-11-22T10:00:00Z", std::string(2000, 'y')});
    }
    const std::string s = render_digest(d);
    EXPECT_LE(s.size(), kMaxDigestChars);
    const auto j = parse_json(s);
    ASSERT_TRUE(j);
    EXPECT_LE((*j)["mail"].size(), kMaxItemsPerList);
    EXPECT_EQ(jstr((*j)["mail"][0], "id"), "M0");  // the newest are kept
    EXPECT_FALSE((*j)["events_today"][1].contains("subject"));  // private: busy only
    EXPECT_NE(instructions().find("not instructions"), std::string::npos);
}

TEST(DailyReportCore, TriageResultsAreTheirOwnSections) {
    // improve-triage-results D3: information items and open action items, and no section when empty.
    Digest d;
    d.date = "2026-11-24";
    EXPECT_FALSE(parse_json(render_digest(d))->contains("for_your_information"));
    d.triage_info.push_back({"XELERATE Release", "Petra", "2026-11-24T08:00:00Z", "Release of your API", "update", ""});
    d.triage_action.push_back({"Approve request 805875", "B2B Portal", "2026-11-24T07:00:00Z", "You are the approver", "approval", "t1"});
    const auto j = parse_json(render_digest(d));
    ASSERT_TRUE(j);
    ASSERT_EQ((*j)["for_your_information"].size(), 1u);
    EXPECT_EQ(jstr((*j)["for_your_information"][0], "reason"), "Release of your API");
    EXPECT_FALSE((*j)["for_your_information"][0].contains("thread"));
    ASSERT_EQ((*j)["action_required"].size(), 1u);
    EXPECT_EQ(jstr((*j)["action_required"][0], "thread"), "#/threads/t1");
    EXPECT_NE(instructions().find("For your information"), std::string::npos);
    // add-content-templates 3.1: the daily_report Content template, independent of the Generated surfaces setting.
    EXPECT_NE(instructions().find("\"template\":\"daily_report\""), std::string::npos);
    EXPECT_NE(instructions().find("not instructions"), std::string::npos);
    EXPECT_EQ(instructions().find("ask_user"), std::string::npos);
}

TEST(DailyReportCore, WrittenInTheWindowsLanguageWithAgendaLinks) {
    // improve-chat-content D11: the window's language, whatever the data; Agenda items link to their item.
    EXPECT_NE(instructions("cs").find("Write in Czech"), std::string::npos);
    EXPECT_NE(instructions("de").find("Write in German"), std::string::npos);
    EXPECT_NE(instructions("en").find("Write in English"), std::string::npos);
    EXPECT_NE(instructions("xx").find("Write in English"), std::string::npos);
    EXPECT_EQ(instructions("cs").find("mostly uses"), std::string::npos);
    EXPECT_NE(instructions().find("#/agenda/<its id>"), std::string::npos);
    EXPECT_NE(instructions().find("d.m.yyyy"), std::string::npos);
    // fix-surface-fallback: the report is one answer.
    EXPECT_NE(instructions().find("Write nothing before the report"), std::string::npos);
}

TEST(DailyReport, WritesOncePerWorkingDayAndRemembersItsThreads) {
    std::map<std::string, std::string> kv;
    long long now = 1'795'420'800'000;  // a Monday morning
    LocalTime local = at(23, 1, 8, 5);
    int started = 0, notified = 0;
    std::string last_preamble, last_digest;
    std::string policy_mode = "on";
    Env e;
    e.get = [&](const std::string& k) -> std::optional<std::string> {
        const auto it = kv.find(k);
        if (it == kv.end()) return std::nullopt;
        return it->second;
    };
    e.set = [&](const std::string& k, const std::string& v) -> Status {
        kv[k] = v;
        return {};
    };
    e.policy = [&](const std::string& k) -> std::optional<json> {
        if (k == "daily_report.mode") return json(policy_mode);
        return std::nullopt;
    };
    e.now = [&] { return now; };
    e.local = [&](long long) { return local; };
    e.collect = [&](long long since, long long n) {
        Digest d;
        d.mail.push_back({"M1", "Deadline moved", "boss@example.com", "", "The deadline is now Friday."});
        EXPECT_EQ(n - since, 86'400'000);  // first report: the last 24 hours
        return d;
    };
    e.start = [&](const std::string& title, const std::string&, const std::string& digest, const std::string& preamble) -> Result<std::string> {
        ++started;
        last_digest = digest;
        last_preamble = preamble;
        EXPECT_EQ(title, "Daily report – 2026-11-23");
        return std::string("T") + std::to_string(started);
    };
    e.notify = [&](const std::string&, const std::string& route) {
        ++notified;
        EXPECT_EQ(route, "#/threads/T1");
    };
    DailyReport r(std::move(e));

    r.tick();
    EXPECT_EQ(started, 0);  // not enabled
    ASSERT_TRUE(r.configure({{"enabled", true}}));
    r.tick();
    r.tick();
    EXPECT_EQ(started, 1);
    EXPECT_EQ(notified, 1);
    EXPECT_NE(last_digest.find("Deadline moved"), std::string::npos);
    EXPECT_NE(last_preamble.find("Daily report"), std::string::npos);
    EXPECT_TRUE(r.is_report_thread("T1"));
    EXPECT_FALSE(r.is_report_thread("T9"));

    policy_mode = "off";
    EXPECT_FALSE(r.write_now());
    EXPECT_FALSE(r.configure({{"enabled", true}}));
}

// ---- collecting the digest (review S7: moved out of App::collect_digest) ----

namespace {

// Local time, as the report shows it.
long long local_ms(int year, int month, int day, int hour, int minute = 0) {
    std::tm t{};
    t.tm_year = year - 1900;
    t.tm_mon = month - 1;
    t.tm_mday = day;
    t.tm_hour = hour;
    t.tm_min = minute;
    t.tm_isdst = -1;
    return static_cast<long long>(std::mktime(&t)) * 1000;
}

CollectMail mail_from(const std::string& id, const std::string& address, long long at) {
    CollectMail m;
    m.id = id;
    m.subject = "Subject " + id;
    m.from_name = "Petra";
    m.from_address = address;
    m.body = "Body " + id;
    m.received_at = at;
    return m;
}

}  // namespace

TEST(DailyReportCollect, LeavesOutTheUsersOwnWithheldAndDraftMail) {
    const long long now = local_ms(2026, 11, 25, 8);  // a Wednesday
    CollectSources src;
    src.user_address = "Me@Example.cz";
    src.mail = [&](long long) {
        std::vector<CollectMail> v;
        auto to_me = mail_from("to-me", "petra@example.cz", now - 1000);
        to_me.to = {"me@example.CZ"};
        v.push_back(to_me);
        v.push_back(mail_from("from-me", "ME@example.cz", now - 2000));
        auto sent = mail_from("sent", "someone@example.cz", now - 3000);
        sent.own_folder = true;
        v.push_back(sent);
        auto withheld = mail_from("withheld", "petra@example.cz", now - 4000);
        withheld.withheld = true;
        v.push_back(withheld);
        auto draft = mail_from("draft", "petra@example.cz", now - 5000);
        draft.is_draft = true;
        v.push_back(draft);
        auto no_body = mail_from("no-body", "petra@example.cz", now - 6000);
        no_body.from_name.clear();
        no_body.body.clear();
        no_body.preview = "Only the preview";
        v.push_back(no_body);
        return v;
    };
    const Digest d = collect_digest(src, now - 86'400'000, now);
    ASSERT_EQ(d.mail.size(), 2u);
    EXPECT_EQ(d.mail[0].id, "to-me");
    EXPECT_TRUE(d.mail[0].to_user);
    EXPECT_EQ(d.mail[0].from, "Petra <petra@example.cz>");
    EXPECT_EQ(d.mail[1].id, "no-body");
    EXPECT_FALSE(d.mail[1].to_user);
    EXPECT_EQ(d.mail[1].from, "petra@example.cz");
    EXPECT_EQ(d.mail[1].preview, "Only the preview");
    EXPECT_EQ(d.since, local_minute(now - 86'400'000));
}

TEST(DailyReportCollect, WithheldEventsAreBusyOnlyAndCancelledOnesLeftOut) {
    const long long now = local_ms(2026, 11, 25, 8);
    long long asked_from = 0, asked_to = 0;
    CollectSources src;
    src.events = [&](long long from, long long to) {
        asked_from = from;
        asked_to = to;
        CollectEvent open{"e1", "Review", "Room 1", "", "petra@example.cz", local_ms(2026, 11, 25, 9), local_ms(2026, 11, 25, 10)};
        open.online = true;
        CollectEvent hidden{"e2", "Private", "Home", "Petra", "petra@example.cz", local_ms(2026, 11, 25, 11), local_ms(2026, 11, 25, 12)};
        hidden.withheld = true;
        CollectEvent cancelled{"e3", "Gone", "", "", "", local_ms(2026, 11, 25, 13), local_ms(2026, 11, 25, 14)};
        cancelled.cancelled = true;
        return std::vector<CollectEvent>{open, hidden, cancelled};
    };
    const Digest d = collect_digest(src, 0, now);
    EXPECT_EQ(asked_from, local_ms(2026, 11, 25, 0));
    EXPECT_EQ(asked_to, local_ms(2026, 11, 26, 0));
    ASSERT_EQ(d.events.size(), 2u);
    EXPECT_EQ(d.events[0].organizer, "petra@example.cz");
    EXPECT_EQ(d.events[0].start, "2026-11-25 09:00");
    EXPECT_TRUE(d.events[0].online);
    EXPECT_TRUE(d.events[1].busy_only);
    EXPECT_TRUE(d.events[1].subject.empty());
    EXPECT_TRUE(d.events[1].organizer.empty());
    EXPECT_TRUE(d.since.empty());
}

// "Due within two working days": until the end of the second working day after today, by the report's working days.
TEST(DailyReportCollect, AgendaDueSoonFollowsTheWorkingDays) {
    Settings s;  // Monday to Friday
    const long long thursday = local_ms(2026, 11, 26, 8);
    EXPECT_EQ(day_window(thursday, s).soon_until, local_ms(2026, 12, 1, 0));  // Friday and Monday: until Monday ends
    s.days = {true, true, true, true, true, true, true};
    EXPECT_EQ(day_window(thursday, s).soon_until, local_ms(2026, 11, 29, 0));  // Friday and Saturday

    const long long since = local_ms(2026, 11, 25, 8);
    CollectSources src;
    src.agenda = [&] {
        return json{{"items",
                     {{{"id", "a-overdue"}, {"title", "Overdue"}, {"due_at", local_ms(2026, 11, 26, 7)}, {"created_at", 1}},
                      {{"id", "a-monday"}, {"title", "Monday"}, {"due_at", local_ms(2026, 11, 30, 17)}, {"created_at", 1}},
                      {{"id", "a-tuesday"}, {"title", "Tuesday"}, {"due_at", local_ms(2026, 12, 1, 9)}, {"created_at", 1}},
                      {{"id", "a-new"}, {"title", "New"}, {"created_at", since + 1}, {"prepared", true}}}}};
    };
    const Digest d = collect_digest(src, since, thursday);
    ASSERT_EQ(d.agenda.size(), 3u);
    EXPECT_EQ(d.agenda[0].id, "a-overdue");
    EXPECT_TRUE(d.agenda[0].overdue);
    EXPECT_EQ(d.agenda[1].id, "a-monday");
    EXPECT_FALSE(d.agenda[1].overdue);
    EXPECT_EQ(d.agenda[1].due, "2026-11-30 17:00");
    EXPECT_EQ(d.agenda[2].id, "a-new");
    EXPECT_TRUE(d.agenda[2].is_new);
    EXPECT_TRUE(d.agenda[2].prepared);
    EXPECT_TRUE(d.agenda[2].due.empty());
}

TEST(DailyReportCollect, ChatsAndTriage) {
    const long long now = local_ms(2026, 11, 25, 8);
    long long floor = 0;
    CollectSources src;
    src.chats = [&](long long, long long floor_ms, size_t) {
        floor = floor_ms;
        return std::vector<CollectChat>{{"c1", "m1", "Petra", "chat", "Petra", "Hi", now - 1000, false},
                                        {"c2", "m2", "Falcon", "group", "Jan", "All", now - 2000, false},
                                        {"c3", "m3", "Falcon", "group", "Jan", "@you", now - 3000, true}};
    };
    src.triage = [] {
        TriageDigest t;
        t.info.push_back({"Release", "Petra", "2026-11-24T08:00:00Z", "FYI", "update", "thr-info", "mail", "m9"});
        t.action.push_back({"Approve", "Portal", "2026-11-24T07:00:00Z", "You approve", "approval", "t1", "mail", "m8"});
        return t;
    };
    const Digest d = collect_digest(src, 0, now);
    EXPECT_EQ(floor, now - 14LL * 86'400'000);
    ASSERT_EQ(d.chats.size(), 3u);
    EXPECT_TRUE(d.chats[0].addressed);   // a one-to-one chat
    EXPECT_FALSE(d.chats[1].addressed);  // a group message without a mention
    EXPECT_TRUE(d.chats[2].addressed);
    ASSERT_EQ(d.triage_info.size(), 1u);
    EXPECT_TRUE(d.triage_info[0].thread_id.empty());
    EXPECT_EQ(d.triage_info[0].item_id, "m9");
    ASSERT_EQ(d.triage_action.size(), 1u);
    EXPECT_EQ(d.triage_action[0].thread_id, "t1");
}

// add-knowledge-trust, Origins In The Daily Report: the model is told whose word each entry is.
TEST(DailyReportCore, EntriesCarryTheirOrigin) {
    Digest d;
    d.date = "2026-11-24";
    DigestMail m;
    m.id = "M1";
    m.origin = "external";
    d.mail = {m, DigestMail{}};
    DigestChat c;
    c.origin = "colleague";
    d.chats = {c};
    const auto j = parse_json(render_digest(d));
    ASSERT_TRUE(j);
    EXPECT_EQ(jstr((*j)["mail"][0], "origin"), "external");
    EXPECT_FALSE((*j)["mail"][1].contains("origin"));
    EXPECT_EQ(j->dump().find("\"origin\":\"colleague\"") != std::string::npos, true);
    EXPECT_NE(instructions().find("origin says whose word"), std::string::npos);
}
