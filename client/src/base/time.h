#pragma once

#include <chrono>
#include <cstdint>
#include <ctime>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace wb {

using sys_clock = std::chrono::system_clock;

// Clock indirection so token freshness, heartbeats and timers can be tested without waiting.
class Clock {
public:
    virtual ~Clock() = default;
    [[nodiscard]] virtual sys_clock::time_point now() const = 0;
    [[nodiscard]] long long unix_seconds() const {
        return std::chrono::duration_cast<std::chrono::seconds>(now().time_since_epoch()).count();
    }
    [[nodiscard]] long long unix_millis() const {
        return std::chrono::duration_cast<std::chrono::milliseconds>(now().time_since_epoch()).count();
    }
};

class SystemClock final : public Clock {
public:
    [[nodiscard]] sys_clock::time_point now() const override { return sys_clock::now(); }
};

const Clock& system_clock();

std::string iso8601_utc(sys_clock::time_point t);  // 2026-10-22T08:15:30.123Z
std::string iso8601_utc_ms(long long unix_ms);  // iso8601_utc of Unix milliseconds
std::string iso8601_utc_now();
// "20261022-081530": UTC, second precision, safe in file and folder names.
std::string compact_utc_stamp(long long unix_ms);
long long unix_millis_now();
// Unix milliseconds of an ISO-8601 date-time: "2026-10-23T09:12:00Z", fractions of any length, a "+01:00" offset, or no
// zone at all (read as UTC, as Graph's dateTime with timeZone "UTC"). A plain date is midnight UTC. Years 1700-2200 only.
std::optional<long long> parse_iso8601_ms(std::string_view text);
// UTC date-time without a zone suffix and with 7 fraction digits, as Graph's dateTimeTimeZone wants.
std::string iso8601_graph(long long unix_ms);

// ---- Local dates ----
// The computer's local calendar time of Unix milliseconds (localtime; milliseconds before 1970 round toward the past).
std::tm local_tm(long long unix_ms);
// "2026-10-30" and "2026-10-30 09:05" of calendar fields (month 1-12).
std::string date_key(int year, int month, int day);
std::string minute_text(int year, int month, int day, int hour, int minute);
// The local date ("YYYY-MM-DD") and local date and minute ("YYYY-MM-DD hh:mm") of Unix milliseconds.
std::string local_date_key(long long unix_ms);
std::string local_minute_text(long long unix_ms);
// The day number (days since 1970-01-01, rounded toward the past) of Unix milliseconds shifted by a fixed UTC offset.
long long day_index(long long unix_ms, long long tz_offset_min);
// The weekday of a day_index: 0 = Monday ... 6 = Sunday.
int weekday_mon0(long long day);

}  // namespace wb
