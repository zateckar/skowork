#include "base/time.h"

#include <cstdio>
#include <ctime>

namespace wb {

const Clock& system_clock() {
    static const SystemClock clock;
    return clock;
}

namespace {

struct UtcParts {
    long long year, month, day, hour, minute, second, millis;
};

// Splits Unix milliseconds into UTC calendar fields; days before 1970 and negative milliseconds round toward the past
// (civil_from_days, Howard Hinnant).
UtcParts utc_parts(long long unix_ms) {
    long long days = unix_ms / 86'400'000;
    long long rem = unix_ms % 86'400'000;
    if (rem < 0) {
        rem += 86'400'000;
        --days;
    }
    days += 719468;
    const long long era = (days >= 0 ? days : days - 146096) / 146097;
    const long long doe = days - era * 146097;
    const long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const long long mp = (5 * doy + 2) / 153;
    const long long d = doy - (153 * mp + 2) / 5 + 1;
    const long long m = mp < 10 ? mp + 3 : mp - 9;
    return {yoe + era * 400 + (m <= 2 ? 1 : 0), m, d, rem / 3'600'000, rem / 60'000 % 60, rem / 1000 % 60, rem % 1000};
}

}  // namespace

std::string iso8601_utc(sys_clock::time_point t) {
    return iso8601_utc_ms(std::chrono::duration_cast<std::chrono::milliseconds>(t.time_since_epoch()).count());
}

std::string iso8601_utc_ms(long long unix_ms) {
    const UtcParts p = utc_parts(unix_ms);
    char buf[160];  // GCC bounds each long long field at 20 bytes; the timestamp itself is 24
    std::snprintf(buf, sizeof buf, "%04lld-%02lld-%02lldT%02lld:%02lld:%02lld.%03lldZ", p.year, p.month, p.day, p.hour, p.minute,
                  p.second, p.millis);
    return buf;
}

std::string iso8601_utc_now() { return iso8601_utc(sys_clock::now()); }

std::string compact_utc_stamp(long long unix_ms) {
    const UtcParts p = utc_parts(unix_ms);
    char buf[160];
    std::snprintf(buf, sizeof buf, "%04lld%02lld%02lld-%02lld%02lld%02lld", p.year, p.month, p.day, p.hour, p.minute, p.second);
    return buf;
}

long long unix_millis_now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(sys_clock::now().time_since_epoch()).count();
}

namespace {

long long days_from_civil(long long y, long long m, long long d) {
    y -= m <= 2 ? 1 : 0;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const long long yoe = y - era * 400;
    const long long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

bool digits(std::string_view s, size_t at, size_t n, long long& out) {
    if (at + n > s.size()) return false;
    out = 0;
    for (size_t i = at; i < at + n; ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        out = out * 10 + (s[i] - '0');
    }
    return true;
}

}  // namespace

std::optional<long long> parse_iso8601_ms(std::string_view s) {
    long long y = 0, mo = 0, d = 0, h = 0, mi = 0, sec = 0, ms = 0;
    if (!digits(s, 0, 4, y) || s.size() < 10 || s[4] != '-' || !digits(s, 5, 2, mo) || s[7] != '-' || !digits(s, 8, 2, d))
        return std::nullopt;
    if (mo < 1 || mo > 12 || d < 1 || d > 31) return std::nullopt;
    // Only years sys_clock (nanoseconds since 1970) can hold; Graph writes 0001-01-01 for "no date".
    if (y < 1700 || y > 2200) return std::nullopt;
    size_t i = 10;
    long long offset_min = 0;
    if (i < s.size() && (s[i] == 'T' || s[i] == 't' || s[i] == ' ')) {
        if (!digits(s, i + 1, 2, h) || i + 3 >= s.size() || s[i + 3] != ':' || !digits(s, i + 4, 2, mi)) return std::nullopt;
        i += 6;
        if (i < s.size() && s[i] == ':') {
            if (!digits(s, i + 1, 2, sec)) return std::nullopt;
            i += 3;
            if (i < s.size() && (s[i] == '.' || s[i] == ',')) {
                ++i;
                long long scale = 100;
                const size_t start = i;
                while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
                    ms += (s[i] - '0') * scale;
                    scale /= 10;
                    ++i;
                }
                if (i == start) return std::nullopt;
            }
        }
        if (h > 23 || mi > 59 || sec > 60) return std::nullopt;
        if (i < s.size()) {
            if (s[i] == 'Z' || s[i] == 'z') {
                ++i;
            } else if (s[i] == '+' || s[i] == '-') {
                long long oh = 0, om = 0;
                if (!digits(s, i + 1, 2, oh)) return std::nullopt;
                size_t j = i + 3;
                if (j < s.size() && s[j] == ':') ++j;
                if (!digits(s, j, 2, om)) return std::nullopt;
                offset_min = (s[i] == '-' ? -1 : 1) * (oh * 60 + om);
                i = j + 2;
            }
        }
    }
    if (i != s.size()) return std::nullopt;
    const long long days = days_from_civil(y, mo, d);
    return ((days * 86400 + h * 3600 + mi * 60 + sec) - offset_min * 60) * 1000 + ms;
}

std::tm local_tm(long long unix_ms) {
    const auto t = static_cast<std::time_t>(unix_ms / 1000 - (unix_ms % 1000 < 0 ? 1 : 0));
    std::tm out{};
#ifdef _WIN32
    localtime_s(&out, &t);
#else
    localtime_r(&t, &out);
#endif
    return out;
}

std::string date_key(int year, int month, int day) {
    char buf[48];  // GCC bounds each int field at 11 bytes; the date itself is 10
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d", year, month, day);
    return buf;
}

std::string minute_text(int year, int month, int day, int hour, int minute) {
    char buf[80];  // GCC bounds each int field at 11 bytes; the text itself is 16
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d", year, month, day, hour, minute);
    return buf;
}

std::string local_date_key(long long unix_ms) {
    const std::tm t = local_tm(unix_ms);
    return date_key(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
}

std::string local_minute_text(long long unix_ms) {
    const std::tm t = local_tm(unix_ms);
    return minute_text(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min);
}

long long day_index(long long unix_ms, long long tz_offset_min) {
    constexpr long long kDayMs = 86'400'000;
    const long long local = unix_ms + tz_offset_min * 60'000;
    return local >= 0 ? local / kDayMs : (local - kDayMs + 1) / kDayMs;
}

int weekday_mon0(long long day) { return static_cast<int>(((day + 3) % 7 + 7) % 7); }  // 1970-01-01 was a Thursday

std::string iso8601_graph(long long unix_ms) {
    const auto t = sys_clock::time_point(std::chrono::milliseconds(unix_ms));
    std::string s = iso8601_utc(t);  // ...SS.mmmZ
    s.pop_back();
    return s + "0000";
}

}  // namespace wb
