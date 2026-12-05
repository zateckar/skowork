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
    EXPECT_EQ(compact_utc_stamp(-1), "19691231-235959");
}

TEST(Time, FormatsTimesBefore1970) {
    EXPECT_EQ(iso8601_utc_ms(-1), "1969-12-31T23:59:59.999Z");
    EXPECT_EQ(iso8601_utc_ms(-1000), "1969-12-31T23:59:59.000Z");
    EXPECT_EQ(iso8601_utc_ms(-86'400'000), "1969-12-31T00:00:00.000Z");
    EXPECT_EQ(iso8601_utc_ms(-86'400'001), "1969-12-30T23:59:59.999Z");
    EXPECT_EQ(iso8601_utc_ms(-2'208'988'800'000), "1900-01-01T00:00:00.000Z");
    EXPECT_EQ(iso8601_utc(sys_clock::time_point(std::chrono::milliseconds(-1))), "1969-12-31T23:59:59.999Z");
    EXPECT_EQ(parse_iso8601_ms(iso8601_utc_ms(-123'456'789)), -123'456'789);
    EXPECT_EQ(iso8601_utc_ms(*parse_iso8601_ms("2024-02-29T00:00:00Z")), "2024-02-29T00:00:00.000Z");
}

TEST(Time, FormatsCalendarFields) {
    EXPECT_EQ(date_key(2026, 3, 7), "2026-03-07");
    EXPECT_EQ(minute_text(2026, 3, 7, 9, 5), "2026-03-07 09:05");
}

TEST(Time, LocalHelpersAgreeWithLocalTime) {
    for (const long long ms : {kNoonUtc, kNoonUtc + 11 * 3600 * 1000LL + 59 * 60'000 + 999, 1'709'164'800'000LL}) {
        const std::tm t = local_tm(ms);
        std::tm copy = t;
        copy.tm_isdst = -1;
        EXPECT_EQ(static_cast<long long>(std::mktime(&copy)), ms / 1000);  // local_tm is the inverse of mktime
        EXPECT_EQ(local_date_key(ms), date_key(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday));
        EXPECT_EQ(local_minute_text(ms), minute_text(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min));
        EXPECT_EQ(local_minute_text(ms).substr(0, 10), local_date_key(ms));
    }
}

TEST(Time, DayIndexRoundsTowardThePastAndHonoursTheOffset) {
    constexpr long long kDay = 86'400'000;
    EXPECT_EQ(day_index(0, 0), 0);
    EXPECT_EQ(day_index(kDay - 1, 0), 0);
    EXPECT_EQ(day_index(kDay, 0), 1);
    EXPECT_EQ(day_index(-1, 0), -1);
    EXPECT_EQ(day_index(-kDay, 0), -1);
    EXPECT_EQ(day_index(-kDay - 1, 0), -2);
    EXPECT_EQ(day_index(kDay - 3'600'000, 60), 1);  // 23:00 UTC is the next day at UTC+1
    EXPECT_EQ(day_index(3'600'000, -120), -1);      // 01:00 UTC is the day before at UTC-2
    EXPECT_EQ(day_index(kNoonUtc, 0), (kNoonUtc - 12 * 3'600'000) / kDay);
}

TEST(Time, WeekdaysStartOnMonday) {
    EXPECT_EQ(weekday_mon0(0), 3);   // 1970-01-01, a Thursday
    EXPECT_EQ(weekday_mon0(4), 0);   // 1970-01-05, a Monday
    EXPECT_EQ(weekday_mon0(-1), 2);  // 1969-12-31, a Wednesday
    EXPECT_EQ(weekday_mon0(-4), 6);  // 1969-12-28, a Sunday
    EXPECT_EQ(weekday_mon0(day_index(kNoonUtc, 0)), 4);  // 2026-10-30, a Friday
}
