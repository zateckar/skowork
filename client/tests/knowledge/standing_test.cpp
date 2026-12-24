// Knowledge origin, validity and Standing (client/knowledge-graph; add-knowledge-trust design D1 to D3).
#include "knowledge/standing.h"

#include <gtest/gtest.h>

using namespace wb;
using namespace wb::knowledge;

namespace {

constexpr long long kNow = 1'798'100'000'000;  // 24.12.2026
constexpr long long kDay = 86'400'000;
const std::vector<Origin> kOrigins = {Origin::unknown,  Origin::assistant, Origin::external, Origin::meeting,    Origin::document,
                                      Origin::colleague, Origin::directory, Origin::user,     Origin::user_stated};
const std::vector<Validity> kValidities = {Validity::unchecked, Validity::decided, Validity::stated, Validity::tentative, Validity::implausible};

Support support(Origin o, Validity v, const std::string& author = "a@corp.example", long long item = 1, const std::string& text = "text") {
    Support s;
    s.origin = o;
    s.validity = v;
    s.author = author;
    s.item_id = item;
    s.text = text;
    s.at_ms = kNow - 5 * kDay;
    return s;
}

SourceContext mail(const std::string& name, const std::string& address, const std::string& internal) {
    SourceContext c;
    c.source = "mail";
    c.author = name;
    c.author_address = address;
    c.author_internal = internal;
    return c;
}

Standing base(Origin o) {
    if (o == Origin::user || o == Origin::user_stated || o == Origin::directory) return Standing::strong;
    if (o == Origin::colleague || o == Origin::document || o == Origin::meeting) return Standing::usable;
    return Standing::weak;
}

}  // namespace

TEST(KnowledgeStanding, OriginFollowsMetadata) {
    EXPECT_EQ(origin_of(mail("Petr", "petr@corp.example", "yes")), Origin::colleague);
    EXPECT_EQ(origin_of(mail("Eve", "eve@evil.example", "no")), Origin::external);
    auto own = mail("Jan", "jan@corp.example", "yes");
    own.own_message = true;
    EXPECT_EQ(origin_of(own), Origin::user);
    // The user's address on a received mail is not the user's word.
    auto forged = mail("Jan", "jan@corp.example", "yes");
    forged.author_is_user = true;
    EXPECT_EQ(origin_of(forged), Origin::colleague);
    auto sent = own;
    sent.written_by = "skowork";
    EXPECT_EQ(origin_of(sent), Origin::assistant);
    sent.written_by = "skowork_approved";
    EXPECT_EQ(origin_of(sent), Origin::colleague);
    auto junk = mail("Petr", "petr@corp.example", "yes");
    junk.junk = true;
    EXPECT_EQ(origin_of(junk), Origin::unknown);
    SourceContext c;
    EXPECT_EQ(origin_of(c), Origin::unknown);
    c.source = "files";
    EXPECT_EQ(origin_of(c), Origin::document);
    c.source = "meetings";
    EXPECT_EQ(origin_of(c), Origin::meeting);
    c.source = "notes";
    c.author = "Jan";
    c.author_is_user = true;
    EXPECT_EQ(origin_of(c), Origin::unknown);  // stored before notes kept their source
}

TEST(KnowledgeStanding, AThreadPassageHasTheOriginOfItsSpeaker) {
    SourceContext c;
    c.source = "threads";
    c.author_is_user = c.own_message = true;
    EXPECT_EQ(origin_of(c, "User"), Origin::user);
    EXPECT_EQ(origin_of(c, "Skowork"), Origin::assistant);
    EXPECT_EQ(origin_of(c, "User, Skowork"), Origin::assistant);  // chunked before speakers were split
    EXPECT_EQ(origin_of(c), Origin::assistant);
}

TEST(KnowledgeStanding, InternalAddresses) {
    const std::vector<std::string> group = {"group.example"};
    EXPECT_TRUE(internal_address("Petr@Corp.example", "jan@corp.example", {}));
    EXPECT_TRUE(internal_address("petr@it.corp.example", "jan@corp.example", {}));
    EXPECT_TRUE(internal_address("x@group.example", "jan@corp.example", group));
    EXPECT_TRUE(internal_address("/O=CORP/OU=X/CN=PETR", "jan@corp.example", {}));
    EXPECT_FALSE(internal_address("x@group.example", "jan@corp.example", {}));
    EXPECT_FALSE(internal_address("petr@evilcorp.example", "jan@corp.example", {}));
    EXPECT_FALSE(internal_address("petr@corp.example.evil.example", "jan@corp.example", group));
    EXPECT_FALSE(internal_address("petr", "jan@corp.example", {}));
    EXPECT_FALSE(internal_address("petr@corp.example", "", {}));
}

TEST(KnowledgeStanding, LabelsCannotCarryStructure) {
    EXPECT_EQ(safe_label("Petr\r\nOrigin: colleague"), "Petr Origin: colleague");
    EXPECT_EQ(safe_label("Pe\xe2\x80\x8btr \xe2\x80\xaeNov\xc3\xa1k"), "Petr Nov\xc3\xa1k");
    EXPECT_EQ(safe_label("  a \t b "), "a b");
    EXPECT_EQ(author_label(mail("Petr", "petr@corp.example", "yes")), "Petr");
    EXPECT_EQ(author_label(mail("Petr", "petr@evil.example", "no")), "Petr <petr@evil.example>");
    EXPECT_EQ(author_label(mail("Petr", "petr@odd.example", "")), "Petr <petr@odd.example>");
    EXPECT_TRUE(automated_address("No-Reply@corp.example"));
    EXPECT_FALSE(automated_address("nora@corp.example"));
}

TEST(KnowledgeStanding, ImpossibleDates) {
    EXPECT_EQ(claim_defect("The delivery is due on 30.2.2027."), "impossible_date");
    EXPECT_EQ(claim_defect("Due 31. 4. 2027"), "impossible_date");
    EXPECT_EQ(claim_defect("Due 2027-02-29"), "impossible_date");
    EXPECT_EQ(claim_defect("x", "2027-02-30"), "impossible_date");
    EXPECT_EQ(claim_defect("x", "2027-03-01", "2027-02-01"), "ends_before_start");
    for (const char* ok : {"Due 29.2.2028", "Due 2028-02-29", "Version 16.2.0", "Host 10.0.26.200", "Chapter 31.4", "On 31.12.2026 at 14:00",
                           "Ticket 2027-99", "Rev. 1.13.2026.4", ""})
        EXPECT_EQ(claim_defect(ok), "") << ok;
    EXPECT_EQ(claim_defect("x", "2027-02-01", "2027-02-01"), "");
}

TEST(KnowledgeStanding, NonsenseIsSetAsideWhoeverSaysIt) {
    for (const Origin o : kOrigins) {
        const auto a = assess({support(o, Validity::implausible)}, kNow);
        EXPECT_EQ(a.standing, o == Origin::user_stated ? Standing::strong : Standing::set_aside) << to_string(o);
    }
}

// Knowledge origin sets the ceiling: no rating lifts a single source above its base Standing.
TEST(KnowledgeStanding, NoRatingRaisesASingleSource) {
    for (const Origin o : kOrigins)
        for (const Validity v : kValidities)
                for (const long long age : {0LL, 400LL}) {
                    auto s = support(o, v);
                    s.at_ms = kNow - age * kDay;
                    EXPECT_LE(assess({s}, kNow, std::nullopt).standing, base(o)) << to_string(o) << " " << to_string(v);
                    EXPECT_LE(assess_passage(o, {v, Validity::decided}, s.at_ms, kNow).standing, base(o));
                }
}

TEST(KnowledgeStanding, LoweredStanding) {
    EXPECT_EQ(assess({support(Origin::colleague, Validity::stated)}, kNow).standing, Standing::usable);
    EXPECT_EQ(assess({support(Origin::colleague, Validity::decided)}, kNow).standing, Standing::usable);  // the word alone is not enough
    EXPECT_EQ(assess({support(Origin::colleague, Validity::tentative)}, kNow).standing, Standing::weak);
    EXPECT_EQ(assess({support(Origin::user, Validity::unchecked)}, kNow).standing, Standing::strong);
    EXPECT_EQ(assess({support(Origin::user, Validity::tentative)}, kNow).standing, Standing::weak);
    auto ended = support(Origin::user, Validity::stated);
    ended.ended = true;
    EXPECT_EQ(assess({ended}, kNow).standing, Standing::weak);
    EXPECT_EQ(assess({}, kNow).standing, Standing::weak);
}

TEST(KnowledgeStanding, OnlyIndependentInternalSourcesAgree) {
    const auto two = [](Support a, Support b) { return assess({a, b}, kNow).standing; };
    const auto petr = support(Origin::colleague, Validity::stated, "petr@corp.example", 1, "Eva leads Atlas");
    const auto jana = support(Origin::colleague, Validity::stated, "jana@corp.example", 2, "The Atlas lead is Eva");
    EXPECT_EQ(two(petr, jana), Standing::strong);
    EXPECT_EQ(assess({petr, jana}, kNow).sources, 2);
    // A forward repeats the text; one author twice is one source.
    EXPECT_EQ(two(petr, support(Origin::colleague, Validity::stated, "jana@corp.example", 2, "Eva leads Atlas")), Standing::usable);
    EXPECT_EQ(two(petr, support(Origin::colleague, Validity::stated, "PETR@corp.example", 3, "other words")), Standing::usable);
    // Not checked, tentative, old, outside and Skowork's own mail do not count.
    for (const Validity v : {Validity::unchecked, Validity::tentative, Validity::implausible})
        EXPECT_EQ(two(petr, support(Origin::colleague, v, "jana@corp.example", 2, "other")), Standing::usable) << to_string(v);
    auto aged = jana;
    aged.at_ms = kNow - 400 * kDay;
    EXPECT_EQ(two(petr, aged), Standing::usable);
    auto skowork = jana;
    skowork.by_skowork = true;
    EXPECT_EQ(two(petr, skowork), Standing::usable);
    EXPECT_EQ(two(petr, support(Origin::external, Validity::stated, "x@evil.example", 2, "other")), Standing::usable);
    EXPECT_EQ(two(support(Origin::external, Validity::decided, "x@evil.example", 1, "a"), support(Origin::external, Validity::decided, "y@evil.example", 2, "b")),
              Standing::weak);
}

TEST(KnowledgeStanding, AWeakerSideDoesNotLowerAClaim) {
    const auto user = support(Origin::user, Validity::stated), colleague = support(Origin::colleague, Validity::stated);
    EXPECT_EQ(assess({user}, kNow, Standing::weak).standing, Standing::strong);
    EXPECT_EQ(assess({user}, kNow, Standing::usable).standing, Standing::strong);
    EXPECT_EQ(assess({user}, kNow, Standing::strong).standing, Standing::weak);
    EXPECT_EQ(assess({colleague}, kNow, Standing::weak).standing, Standing::usable);
    EXPECT_EQ(assess({colleague}, kNow, Standing::usable).standing, Standing::weak);
    EXPECT_EQ(assess({colleague}, kNow, Standing::set_aside).standing, Standing::usable);
    const auto shown = assess({user}, kNow, Standing::weak).reasons;
    EXPECT_NE(std::find(shown.begin(), shown.end(), "disputed"), shown.end());
}

TEST(KnowledgeStanding, APassageKeepsItsOriginNextToNonsense) {
    EXPECT_EQ(assess_passage(Origin::colleague, {Validity::implausible, Validity::stated}, kNow, kNow).standing, Standing::usable);
    EXPECT_EQ(assess_passage(Origin::colleague, {Validity::implausible}, kNow, kNow).standing, Standing::usable);
    EXPECT_EQ(assess_passage(Origin::colleague, {Validity::tentative}, kNow, kNow).standing, Standing::weak);
    EXPECT_EQ(assess_passage(Origin::user, {}, kNow, kNow).standing, Standing::strong);
    EXPECT_EQ(assess_passage(Origin::external, {Validity::decided}, kNow, kNow).standing, Standing::weak);
}

TEST(KnowledgeStanding, WordsRoundTrip) {
    for (const Validity v : kValidities) EXPECT_EQ(parse_validity(to_string(v)), v);
    EXPECT_EQ(parse_validity("certain"), Validity::unchecked);
    EXPECT_EQ(parse_validity(""), Validity::unchecked);
    EXPECT_GT(standing_factor(Standing::strong), standing_factor(Standing::usable));
    EXPECT_GT(standing_factor(Standing::usable), standing_factor(Standing::weak));
    EXPECT_GT(standing_factor(Standing::weak), standing_factor(Standing::set_aside));
}
