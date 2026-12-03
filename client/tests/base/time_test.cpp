#include "base/time.h"

#include <gtest/gtest.h>

using namespace wb;

namespace {

constexpr long long kNoonUtc = 1793361600000;  // 2026-10-30T12:00:00Z

}  // namespace

TEST(Time, ParsesUtcAndZoneLessDateTimes) {
    EXPECT_EQ(parse_iso8601_ms("2026-10-30T12:00:00Z"), kNoonUtc);
    EXPECT_EQ(parse_iso8601_ms("2026-10-30t12:00:00z"), kNoonUtc);
    EXPECT_EQ(parse_iso8601_ms("2026-10-30T12:00:00"), kNoonUtc);  // no zone: UTC, as Graph's dateTime with timeZone UTC
    EXPECT_EQ(parse_iso8601_ms("2026-10-30 12:00:00Z"), kNoonUtc);
    EXPECT_EQ(parse_iso8601_ms("2026-10-30T12:00Z"), kNoonUtc);    // seconds are optional
    EXPECT_EQ(parse_iso8601_ms("1970-01-01T00:00:00Z"), 0);
}

TEST(Time, HonoursUtcOffsets) {
    EXPECT_EQ(parse_iso8601_ms("2026-10-30T13:00:00+01:00"), kNoonUtc);
    EXPECT_EQ(parse_iso8601_ms("2026-10-30T13:00:00+0100"), kNoonUtc);
    EXPECT_EQ(parse_iso8601_ms("2026-10-30T06:30:00-05:30"), kNoonUtc);
    EXPECT_EQ(parse_iso8601_ms("2026-10-31T01:45:00+13:45"), kNoonUtc);
}

TEST(Time, ReadsFractionsOfAnyLength) {
    EXPECT_EQ(parse_iso8601_ms("2026-10-30T12:00:00.5Z"), kNoonUtc + 500);
    EXPECT_EQ(parse_iso8601_ms("2026-10-30T12:00:00.123Z"), kNoonUtc + 123);
    EXPECT_EQ(parse_iso8601_ms("2026-10-30T12:00:00.1239999Z"), kNoonUtc + 123);  // Graph's 7 digits, truncated
    EXPECT_EQ(parse_iso8601_ms("2026-10-30T12:00:00,25Z"), kNoonUtc + 250);
    EXPECT_EQ(parse_iso8601_ms("2026-10-30T13:00:00.250+01:00"), kNoonUtc + 250);
}

TEST(Time, PlainDatesAreMidnightUtc) {
    EXPECT_EQ(parse_iso8601_ms("2026-10-30"), kNoonUtc - 12 * 3600 * 1000LL);
    EXPECT_EQ(parse_iso8601_ms("2024-02-29"), 1709164800000);  // leap day
}

TEST(Time, RejectsMalformedAndOutOfRangeText) {
    for (const char* bad : {"", "2026", "2026-10", "2026-13-01", "2026-10-32", "2026-10-30T24:00:00Z", "2026-10-30T12:60:00Z",
                            "2026-10-30T12:00:00.Z", "2026-10-30T12:00:00+1", "2026-10-30T12:00:00Zjunk", "0001-01-01T00:00:00Z",
                            "2300-01-01", "not a date", "2026/10/30"})
        EXPECT_FALSE(parse_iso8601_ms(bad)) << bad;
}

TEST(Time, FormatsMilliseconds) {
    EXPECT_EQ(iso8601_utc_ms(kNoonUtc + 7), "2026-10-30T12:00:00.007Z");
    EXPECT_EQ(iso8601_utc_ms(0), "1970-01-01T00:00:00.000Z");
    EXPECT_EQ(iso8601_utc_ms(kNoonUtc), iso8601_utc(sys_clock::time_point(std::chrono::milliseconds(kNoonUtc))));
    EXPECT_EQ(parse_iso8601_ms(iso8601_utc_ms(kNoonUtc + 999)), kNoonUtc + 999);
    EXPECT_EQ(iso8601_graph(kNoonUtc + 123), "2026-10-30T12:00:00.1230000");
}

TEST(Time, CompactStampsAreUtcSeconds) {
    EXPECT_EQ(compact_utc_stamp(kNoonUtc + 59'999), "20261030-120059");
    EXPECT_EQ(compact_utc_stamp(0), "19700101-000000");
}
