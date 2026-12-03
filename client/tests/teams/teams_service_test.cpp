// client/teams-chats (add-local-outlook-and-teams tasks 3.3, 3.4): the local Teams copy, its sync, events, exclusions,
// window and tools, with the cache read replaced by a scripted Extraction (the decoders are covered by teams_tests).
#include "support/graph_mock.h"

#include "teams/teams_service.h"

#include <algorithm>

using namespace wb;
using namespace wb::teams;

namespace {

constexpr long long kHour = 3'600'000, kDay = 86'400'000;
const std::string kMe = "8:orgid:me", kPetra = "8:orgid:petra";

struct TeamsFixture {
    TeamsFixture() {
        now = unix_millis_now();
        TeamsEnv e;
        e.db = &db.store->db();
        e.clock = &system_clock();
        e.policy = [this](const std::string& k) -> std::optional<json> {
            if (policy.contains(k)) return policy[k];
            return std::nullopt;
        };
        e.background = false;
        e.account = [] { return std::string("jan@example.com"); };
        e.read = [this](const std::filesystem::path&) -> Result<Extraction> {
            ++reads;
            return cache;
        };
        svc = std::make_unique<TeamsService>(std::move(e));
        svc->on_event([this](const TeamsEvent& ev) { events.push_back(ev); });
        cache.user_mri = kMe;
        cache.profiles = {{kMe, "Jan Novák", "jan@example.com"}, {kPetra, "Petra Malá", "petra@example.com"}};
        cache.conversations = {{"19:a_b@unq.gbl.spaces", "chat", "", now}, {"19:grp@thread.v2", "group", "Project Falcon", now}};
    }
    TeamsMessage& say(const std::string& conv, const std::string& id, const std::string& who, const std::string& text, long long at) {
        TeamsMessage m;
        m.id = id;
        m.conversation_id = conv;
        m.sender_mri = who;
        m.sender_name = who == kMe ? "Jan Novák" : "Petra Malá";
        m.text = text;
        m.at_ms = at;
        m.version = "1";
        cache.messages.push_back(m);
        return cache.messages.back();
    }
    std::vector<TeamsEvent> take() { return std::exchange(events, {}); }

    long long now = 0;
    MailDb db;
    json policy = json::object();
    Extraction cache;
    int reads = 0;
    std::unique_ptr<TeamsService> svc;
    std::vector<TeamsEvent> events;
};

int count(const std::vector<TeamsEvent>& v, const std::string& kind) {
    return static_cast<int>(std::count_if(v.begin(), v.end(), [&](const TeamsEvent& e) { return e.kind == kind; }));
}

}  // namespace

TEST(TeamsService, OptInAndPolicy) {
    TeamsFixture fx;
    EXPECT_FALSE(fx.svc->enabled());
    EXPECT_FALSE(fx.svc->sync_now());
    EXPECT_EQ(fx.reads, 0);  // nothing is read before the user turns it on
    fx.policy["teams.mode"] = "off";
    EXPECT_FALSE(fx.svc->configure({{"enabled", true}}));
    fx.policy.erase("teams.mode");
    ASSERT_TRUE(fx.svc->configure({{"enabled", true}}));
    EXPECT_TRUE(fx.svc->enabled());
}

TEST(TeamsService, BackfillThenNewEditedDeletedAndMentions) {
    TeamsFixture fx;
    fx.say("19:a_b@unq.gbl.spaces", "1", kPetra, "Hi Jan", fx.now - 2 * kHour);
    fx.say("19:grp@thread.v2", "2", kPetra, "Supplier B is signed", fx.now - kHour);
    ASSERT_TRUE(fx.svc->configure({{"enabled", true}}));
    auto r = fx.svc->sync_now();
    ASSERT_TRUE(r) << r.error().message;
    EXPECT_EQ(r->messages, 2);
    EXPECT_TRUE(fx.take().empty());  // the first read is a backfill

    fx.say("19:grp@thread.v2", "3", kPetra, "@Jan can you send the test report by Thursday?", fx.now).mention_mris = {kMe};
    fx.say("19:grp@thread.v2", "4", kPetra, "lunch?", fx.now);
    fx.say("19:grp@thread.v2", "5", kMe, "Sure", fx.now);
    fx.cache.messages[0].version = "2";  // edited
    fx.cache.messages[1].deleted = true;
    ASSERT_TRUE(fx.svc->sync_now());
    const auto ev = fx.take();
    EXPECT_EQ(count(ev, "teams.message"), 3);
    EXPECT_EQ(count(ev, "teams.updated"), 1);
    EXPECT_EQ(count(ev, "teams.deleted"), 1);
    const auto mention = std::find_if(ev.begin(), ev.end(), [](const TeamsEvent& e) { return e.message_id == "3"; });
    ASSERT_NE(mention, ev.end());
    EXPECT_TRUE(mention->addressed);
    const auto lunch = std::find_if(ev.begin(), ev.end(), [](const TeamsEvent& e) { return e.message_id == "4"; });
    EXPECT_FALSE(lunch->addressed);
    const auto own = std::find_if(ev.begin(), ev.end(), [](const TeamsEvent& e) { return e.message_id == "5"; });
    EXPECT_TRUE(own->mine);
    const auto edited = std::find_if(ev.begin(), ev.end(), [](const TeamsEvent& e) { return e.kind == "teams.updated"; });
    EXPECT_TRUE(edited->addressed);  // a one-to-one chat
    EXPECT_FALSE(fx.svc->message("19:grp@thread.v2", "2"));

    // Read again with nothing new: no events.
    ASSERT_TRUE(fx.svc->sync_now());
    EXPECT_TRUE(fx.take().empty());
    const auto stored = fx.svc->message("19:grp@thread.v2", "3");
    ASSERT_TRUE(stored);
    EXPECT_TRUE(stored->mentions_me);
    EXPECT_EQ(stored->sender_email, "petra@example.com");
}

TEST(TeamsService, ExclusionsAndWindow) {
    TeamsFixture fx;
    fx.policy["teams.sync_days"] = 7;
    fx.say("19:grp@thread.v2", "old", kPetra, "ancient", fx.now - 10 * kDay);
    fx.say("19:grp@thread.v2", "g1", kPetra, "group text", fx.now - kHour);
    fx.say("19:a_b@unq.gbl.spaces", "c1", kPetra, "private chat", fx.now - kHour);
    ASSERT_TRUE(fx.svc->configure({{"enabled", true}}));
    ASSERT_TRUE(fx.svc->sync_now());
    EXPECT_FALSE(fx.svc->message("19:grp@thread.v2", "old"));
    ASSERT_TRUE(fx.svc->exclude("19:a_b@unq.gbl.spaces", true));
    EXPECT_FALSE(fx.svc->message("19:a_b@unq.gbl.spaces", "c1"));
    EXPECT_EQ(count(fx.take(), "teams.deleted"), 1);
    ASSERT_TRUE(fx.svc->sync_now());
    EXPECT_FALSE(fx.svc->message("19:a_b@unq.gbl.spaces", "c1"));  // stays excluded
    EXPECT_TRUE(fx.svc->search("private", "", "", 0, 0, 10).empty());

    fx.policy["teams.excluded_types"] = json::array({"group"});
    fx.say("19:grp@thread.v2", "g2", kPetra, "more group text", fx.now);
    ASSERT_TRUE(fx.svc->sync_now());
    EXPECT_FALSE(fx.svc->message("19:grp@thread.v2", "g2"));
}

TEST(TeamsService, UnrecognisedCacheLeavesTheCopy) {
    TeamsFixture fx;
    fx.say("19:grp@thread.v2", "g1", kPetra, "kept", fx.now - kHour);
    ASSERT_TRUE(fx.svc->configure({{"enabled", true}}));
    ASSERT_TRUE(fx.svc->sync_now());
    fx.cache = Extraction{};
    fx.cache.decode_errors = 12;
    auto r = fx.svc->sync_now();
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, "unrecognised");
    EXPECT_TRUE(fx.svc->message("19:grp@thread.v2", "g1"));
    EXPECT_FALSE(jstr(fx.svc->status(), "error").empty());
}

TEST(TeamsService, ToolsSearchAndRead) {
    TeamsFixture fx;
    fx.say("19:grp@thread.v2", "g1", kPetra, "The cost estimate is due Friday", fx.now - kHour);
    fx.say("19:grp@thread.v2", "g2", kMe, "Noted", fx.now - kHour + 60'000);
    ASSERT_TRUE(fx.svc->configure({{"enabled", true}}));
    ASSERT_TRUE(fx.svc->sync_now());
    std::map<std::string, runtime::ToolDef> tools;
    for (auto& t : fx.svc->tools()) tools[t.id] = std::move(t);
    ASSERT_TRUE(tools.count("teams.search") && tools.count("teams.read"));
    EXPECT_EQ(tools["teams.search"].risk, runtime::Risk::read);
    runtime::ToolContext ctx;
    auto out = tools["teams.search"].run(ctx, {{"query", "cost estim"}});
    ASSERT_TRUE(out.ok) << out.content;
    auto j = parse_json(out.content);
    ASSERT_EQ((*j)["results"].size(), 1u) << out.content;
    EXPECT_EQ(jstr((*j)["results"][0], "conversation"), "Project Falcon");
    ASSERT_TRUE(out.provenance);
    EXPECT_EQ(out.provenance->source_kind, "teams");
    out = tools["teams.read"].run(ctx, {{"conversation_id", "19:grp@thread.v2"}, {"message_id", "g1"}});
    ASSERT_TRUE(out.ok) << out.content;
    EXPECT_EQ((*parse_json(out.content))["messages"].size(), 2u);
    const std::string day = fx.svc->day_text("19:grp@thread.v2", fx.now - kDay, fx.now + kDay);
    EXPECT_NE(day.find("Petra Malá: The cost estimate is due Friday"), std::string::npos);
}

TEST(TeamsService, ForgetDeletesTheCopy) {
    TeamsFixture fx;
    fx.say("19:grp@thread.v2", "g1", kPetra, "x", fx.now);
    ASSERT_TRUE(fx.svc->configure({{"enabled", true}}));
    ASSERT_TRUE(fx.svc->sync_now());
    ASSERT_TRUE(fx.svc->forget());
    EXPECT_FALSE(fx.svc->enabled());
    EXPECT_EQ(jint(fx.svc->status(), "messages", -1), 0);
}

TEST(TeamsService, TurningBackOnAndUnexcludingPublishNothingForOldMessages) {
    TeamsFixture fx;
    fx.say("19:grp@thread.v2", "g1", kPetra, "first", fx.now - kHour);
    ASSERT_TRUE(fx.svc->configure({{"enabled", true}}));
    ASSERT_TRUE(fx.svc->sync_now());
    ASSERT_TRUE(fx.svc->configure({{"enabled", false}}));
    fx.say("19:grp@thread.v2", "g2", kPetra, "while off", fx.now);
    ASSERT_TRUE(fx.svc->configure({{"enabled", true}}));
    ASSERT_TRUE(fx.svc->sync_now());
    EXPECT_EQ(count(fx.take(), "teams.message"), 0);  // the first read after turning on is a backfill again

    ASSERT_TRUE(fx.svc->exclude("19:grp@thread.v2", true));
    EXPECT_EQ(count(fx.take(), "teams.deleted"), 2);
    ASSERT_TRUE(fx.svc->exclude("19:grp@thread.v2", false));
    ASSERT_TRUE(fx.svc->sync_now());
    EXPECT_EQ(count(fx.take(), "teams.message"), 0);  // its messages come back without events
    EXPECT_TRUE(fx.svc->message("19:grp@thread.v2", "g2"));
    fx.say("19:grp@thread.v2", "g3", kPetra, "new", fx.now);
    ASSERT_TRUE(fx.svc->sync_now());
    EXPECT_EQ(count(fx.take(), "teams.message"), 1);  // later messages are events again
}

TEST(TeamsService, PolicyExcludedTypesLeaveTheStoredCopy) {
    TeamsFixture fx;
    fx.say("19:grp@thread.v2", "g1", kPetra, "x", fx.now);
    fx.say("19:meeting_abc@thread.v2", "mt1", kPetra, "meeting note", fx.now);  // no conversation record: typed by its id
    ASSERT_TRUE(fx.svc->configure({{"enabled", true}}));
    ASSERT_TRUE(fx.svc->sync_now());
    EXPECT_TRUE(fx.svc->message("19:meeting_abc@thread.v2", "mt1"));
    fx.policy["teams.excluded_types"] = json::array({"group", "meeting"});
    ASSERT_TRUE(fx.svc->sync_now());
    EXPECT_FALSE(fx.svc->message("19:grp@thread.v2", "g1"));
    EXPECT_FALSE(fx.svc->message("19:meeting_abc@thread.v2", "mt1"));
    EXPECT_TRUE(fx.svc->search("", "", "", 0, 0, 50).empty());
}

TEST(TeamsService, TheUsersOwnMessagesAreMarkedOnceTheUserIsKnown) {
    TeamsFixture fx;
    fx.cache.user_mri.clear();
    fx.cache.profiles.clear();  // nothing tells who the user is yet
    fx.say("19:grp@thread.v2", "g1", kMe, "mine", fx.now);
    ASSERT_TRUE(fx.svc->configure({{"enabled", true}}));
    ASSERT_TRUE(fx.svc->sync_now());
    EXPECT_FALSE(fx.svc->message("19:grp@thread.v2", "g1")->mine);
    fx.cache.user_mri = kMe;
    ASSERT_TRUE(fx.svc->sync_now());
    EXPECT_TRUE(fx.svc->message("19:grp@thread.v2", "g1")->mine);
}

// close-replied-work D5: the user replied to a Teams message when a later message of the user is in the same
// conversation, and in a channel in the same thread; an earlier message or the user's own message never counts.
TEST(TeamsService, UserRepliedIsALaterOwnMessageAndInAChannelTheSameThread) {
    TeamsFixture fx;
    const std::string chat = "19:a_b@unq.gbl.spaces", group = "19:grp@thread.v2", channel = "19:chan@thread.tacv2";
    fx.cache.conversations.push_back({channel, "channel", "General", fx.now});
    fx.say(chat, "c0", kMe, "Morning", fx.now - 3 * kHour);
    fx.say(chat, "c1", kPetra, "Can you send the slides?", fx.now - 2 * kHour);
    fx.say(group, "g1", kPetra, "@Jan budget numbers?", fx.now - 2 * kHour);
    fx.say(channel, "t1", kPetra, "@Jan please review", fx.now - 2 * kHour);
    fx.say(channel, "t2", kPetra, "Other topic", fx.now - 2 * kHour);
    ASSERT_TRUE(fx.svc->configure({{"enabled", true}}));
    ASSERT_TRUE(fx.svc->sync_now());
    EXPECT_FALSE(fx.svc->user_replied(chat, "c1"));  // the user's earlier message is not a reply
    EXPECT_FALSE(fx.svc->user_replied(chat, "c0"));  // the user's own message
    EXPECT_FALSE(fx.svc->user_replied(chat, "missing"));

    fx.say(chat, "c2", kMe, "Sent", fx.now - kHour);
    fx.say(group, "g2", kMe, "Here they are", fx.now - kHour);
    fx.say(channel, "t2r", kMe, "Agreed", fx.now - kHour).parent_id = "t2";  // a different thread of the channel
    ASSERT_TRUE(fx.svc->sync_now());
    EXPECT_TRUE(fx.svc->user_replied(chat, "c1"));
    EXPECT_FALSE(fx.svc->user_replied(chat, "c2"));  // the reply itself is the user's
    EXPECT_TRUE(fx.svc->user_replied(group, "g1"));
    EXPECT_TRUE(fx.svc->user_replied(channel, "t2"));
    EXPECT_FALSE(fx.svc->user_replied(channel, "t1"));  // nothing yet in the mention's thread

    fx.say(channel, "t1r", kMe, "Done", fx.now - kHour / 2).parent_id = "t1";
    ASSERT_TRUE(fx.svc->sync_now());
    EXPECT_TRUE(fx.svc->user_replied(channel, "t1"));
}

// The local copy's reads (client/teams-chats Teams Tools; client/daily-report and client/agenda read them): a time window
// oldest first, paging before and after a message, and system messages never listed.
TEST(TeamsService, MessagesByWindowAndPage) {
    TeamsFixture fx;
    const std::string g = "19:grp@thread.v2";
    fx.say(g, "a", kPetra, "one", fx.now - 4 * kHour);
    fx.say(g, "b", kPetra, "two", fx.now - 3 * kHour);
    fx.say(g, "c", kMe, "three", fx.now - 150 * 60'000);
    fx.say(g, "d", kPetra, "four", fx.now - 2 * kHour);
    fx.say(g, "s", kPetra, "Petra joined", fx.now - 2 * kHour).system = true;
    fx.say(g, "e", kPetra, "five", fx.now - kHour);
    ASSERT_TRUE(fx.svc->configure({{"enabled", true}}));
    ASSERT_TRUE(fx.svc->sync_now());
    const auto ids = [](const std::vector<StoredTeamsMessage>& v) {
        std::string out;
        for (const auto& m : v) out += m.id;
        return out;
    };
    EXPECT_EQ(ids(fx.svc->messages(g, 0, fx.now, 100)), "abcde");
    EXPECT_EQ(ids(fx.svc->messages(g, fx.now - 3 * kHour, fx.now - kHour, 100)), "bcd");  // [from, to)
    EXPECT_EQ(ids(fx.svc->messages(g, 0, fx.now, 2)), "de");                              // the newest, oldest first
    EXPECT_EQ(ids(fx.svc->messages_before(g, fx.now - 150 * 60'000, "c", 0, 10)), "ab");
    EXPECT_EQ(ids(fx.svc->messages_before(g, fx.now - kHour, "e", 0, 2)), "cd");
    EXPECT_EQ(ids(fx.svc->messages_before(g, fx.now - kHour, "e", fx.now - 2 * kHour, 10)), "d");
    EXPECT_TRUE(fx.svc->messages_before(g, fx.now, "z", 0, 0).empty());
    EXPECT_EQ(ids(fx.svc->messages_after(g, fx.now - 3 * kHour, "b", fx.now, 10)), "cde");
    EXPECT_EQ(ids(fx.svc->messages_after(g, fx.now - 3 * kHour, "b", fx.now - kHour, 10)), "cd");
    EXPECT_EQ(ids(fx.svc->messages_after(g, 0, "", fx.now, 1)), "a");
    EXPECT_TRUE(fx.svc->messages("19:none", 0, fx.now, 10).empty());
}

// client/daily-report: messages from others since a time, addressed to the user (a mention or a one-to-one chat) or in
// a conversation the user wrote in since active_since; newest first; the user's own and system messages never.
TEST(TeamsService, RelevantSinceForTheDailyReport) {
    TeamsFixture fx;
    const std::string chat = "19:a_b@unq.gbl.spaces", group = "19:grp@thread.v2", quiet = "19:quiet@thread.v2";
    fx.cache.conversations.push_back({quiet, "group", "Quiet", fx.now});
    fx.say(chat, "c1", kPetra, "Hi Jan", fx.now - 3 * kHour);
    fx.say(chat, "c0", kPetra, "before", fx.now - 3 * kDay);
    fx.say(group, "g1", kPetra, "@Jan budget?", fx.now - 2 * kHour).mention_mris = {kMe};
    fx.say(quiet, "q1", kPetra, "lunch?", fx.now - 2 * kHour - 1000);
    fx.say(quiet, "q2", kPetra, "anyone?", fx.now - kHour);
    fx.say(quiet, "qs", kPetra, "Petra renamed the chat", fx.now - kHour).system = true;
    fx.say(chat, "c2", kMe, "Sure", fx.now - kHour / 2);
    ASSERT_TRUE(fx.svc->configure({{"enabled", true}}));
    ASSERT_TRUE(fx.svc->sync_now());
    const auto ids = [](const std::vector<StoredTeamsMessage>& v) {
        std::string out;
        for (const auto& m : v) out += m.id + " ";
        return out;
    };
    EXPECT_EQ(ids(fx.svc->relevant_since(fx.now - kDay, fx.now - kDay, 10)), "g1 c1 ");
    // The user wrote in the quiet group: its messages from others count too.
    fx.say(quiet, "q3", kMe, "me too", fx.now - 10 * kHour);
    ASSERT_TRUE(fx.svc->sync_now());
    EXPECT_EQ(ids(fx.svc->relevant_since(fx.now - kDay, fx.now - kDay, 10)), "q2 g1 q1 c1 ");
    EXPECT_EQ(ids(fx.svc->relevant_since(fx.now - kDay, fx.now - 5 * kHour, 10)), "g1 c1 ");  // written there too long ago
    EXPECT_EQ(ids(fx.svc->relevant_since(fx.now - kDay, fx.now - kDay, 2)), "q2 g1 ");
}

// A conversation's name: its topic, else the other people in it, else what kind of conversation it is.
TEST(TeamsService, ConversationNamesAndIds) {
    TeamsFixture fx;
    fx.cache.conversations = {{"19:a_b@unq.gbl.spaces", "chat", "", fx.now - kHour},
                              {"19:grp@thread.v2", "group", "Project Falcon", fx.now},
                              {"19:empty@thread.v2", "meeting", "", fx.now - kDay}};
    fx.say("19:a_b@unq.gbl.spaces", "c1", kPetra, "Hi", fx.now - kHour);
    fx.say("19:a_b@unq.gbl.spaces", "c2", kMe, "Hello", fx.now - kHour);
    ASSERT_TRUE(fx.svc->configure({{"enabled", true}}));
    ASSERT_TRUE(fx.svc->sync_now());
    EXPECT_EQ(fx.svc->conversation_ids(),
              (std::vector<std::string>{"19:grp@thread.v2", "19:a_b@unq.gbl.spaces", "19:empty@thread.v2"}));  // newest activity first
    const auto chat = fx.svc->conversation("19:a_b@unq.gbl.spaces");
    ASSERT_TRUE(chat);
    EXPECT_EQ(chat->type, "chat");
    EXPECT_EQ(fx.svc->display_name(*chat), "Petra Malá");
    EXPECT_EQ(fx.svc->display_name(*fx.svc->conversation("19:grp@thread.v2")), "Project Falcon");
    EXPECT_EQ(fx.svc->display_name(*fx.svc->conversation("19:empty@thread.v2")), "Meeting chat");
    EXPECT_FALSE(fx.svc->conversation("19:none"));
}

// Knowledge items (client/knowledge-graph Teams Chat Source): one per conversation and local day; a malformed id or a
// day without messages is no item.
TEST(TeamsService, KnowledgeItemsPerConversationDay) {
    TeamsFixture fx;
    const std::string g = "19:grp@thread.v2";
    fx.say(g, "g1", kPetra, "Supplier B is signed", fx.now - kHour);
    fx.say(g, "g0", kPetra, "Older news", fx.now - 3 * kDay);
    EXPECT_TRUE(fx.svc->knowledge_ids().empty());  // not turned on
    ASSERT_TRUE(fx.svc->configure({{"enabled", true}}));
    ASSERT_TRUE(fx.svc->sync_now());
    const std::string today = TeamsService::day_id(g, fx.now - kHour);
    const auto ids = fx.svc->knowledge_ids();
    EXPECT_EQ(ids.size(), 2u);
    EXPECT_NE(std::find(ids.begin(), ids.end(), today), ids.end());
    const auto item = fx.svc->knowledge_item(today);
    ASSERT_TRUE(item);
    EXPECT_EQ(jstr(*item, "ref"), "teams:" + g);
    EXPECT_NE(jstr(*item, "title").find("Project Falcon"), std::string::npos);
    EXPECT_NE(jstr(*item, "body").find("Supplier B is signed"), std::string::npos);
    EXPECT_EQ(jstr(*item, "body").find("Older news"), std::string::npos);
    EXPECT_FALSE(fx.svc->knowledge_item(g));                    // no day
    EXPECT_FALSE(fx.svc->knowledge_item(g + "|2026-1-1"));     // not a date
    EXPECT_FALSE(fx.svc->knowledge_item(g + "|2001-01-01"));   // no messages that day
    EXPECT_FALSE(fx.svc->knowledge_item("19:none|2026-11-30"));
}
