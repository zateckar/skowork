// Text formatting of the window: sizes, durations, relative times. Ported from the web UI's format.ts; the
// locale-specific parts come from the string bundles, dates in full from the Windows layer.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/json.h"
#include "ui/strings.h"

namespace wb::shell {

// A cron schedule in words (improve-plain-information D2): daily, workdays, weekly (one weekday, 0 = Sunday) or hourly
// with a fixed minute and hour; anything else is custom.
struct ScheduleWords {
    std::string kind = "custom";  // daily | workdays | weekly | hourly | custom
    int hour = -1, minute = -1, weekday = -1;
    bool operator==(const ScheduleWords&) const = default;
};
ScheduleWords describe_schedule(std::string_view cron);

// Binary sizes with the units of the window's language (common.size.*): 1536 -> "1.5 KB" ("1,5 kB" in Czech); one
// decimal below 100 of a unit, none for bytes. `decimal` is the language's decimal separator.
std::u16string format_bytes(double bytes, const ui::Strings& s, char decimal = '.');
// Remaining time as a short phrase: "45 s", "12 min", "1 h 5 min"; rounds up to whole minutes above a minute. The units
// are the bundle's common.duration.*.
std::u16string format_duration(double seconds, const ui::Strings& s);
// Elapsed time of a Run: "12 s", "3 min 5 s", "1 h 2 min".
std::u16string format_elapsed(long long ms, const ui::Strings& s);
// How long a tool call took: one decimal under 10 s ("1.4 s"), else as format_elapsed. `decimal` is the separator.
std::u16string format_call_time(long long ms, const ui::Strings& s, char decimal = '.');
// A number of minutes with the short unit: "15 min".
std::u16string format_minutes(long long minutes, const ui::Strings& s);
// Whole percentages of `capacity` for the given parts and the free rest, which add up to 100 (largest remainder). A
// total above the capacity leaves no free share. Empty when the capacity is not positive.
std::vector<int> whole_shares(const std::vector<long long>& parts, long long capacity);
// Relative time of an ISO timestamp for list entries: "now", "5 min ago", "yesterday", "3 days ago"; older ones go
// through `date` (milliseconds since the epoch -> a localised date). Empty for an unreadable timestamp.
std::u16string format_relative(const std::string& iso, long long now_ms, const ui::Strings& s,
                               const std::function<std::u16string(long long)>& date);
// A local wall-clock time. The Windows layer converts a moment with the UTC offset in effect at that moment.
struct LocalTime {
    int year = 0, month = 0, day = 0, hour = 0, minute = 0;
};
using ToLocalTime = std::function<std::optional<LocalTime>(long long unix_ms)>;
// The window's one date and time format, in every language (client/work-inbox Local Dates And Numbers): 24-hour time
// ("15:00") and day.month.year ("27.11.2026").
std::u16string format_hh_mm(const LocalTime& t);
std::u16string format_d_m_y(const LocalTime& t);
// A local time of day; "—" when the moment has no local time.
std::u16string format_clock(long long unix_ms, const ToLocalTime& local);
// The local date of a moment, without the time; empty when it has none.
std::u16string format_day(long long unix_ms, const ToLocalTime& local);
// A moment: the time on the day of `now_ms`, the date and time otherwise; empty when it has no local time.
std::u16string format_moment(long long unix_ms, long long now_ms, const ToLocalTime& local);
// The local date of an ISO 8601 moment, or of a calendar date ("2026-11-26", no time zone applies); the text itself if
// it is neither.
std::u16string format_date_of(const std::string& iso, const ToLocalTime& local);
// An ISO 8601 moment as format_moment shows it; the text itself if it is not one.
std::u16string format_moment_of(const std::string& iso, long long now_ms, const ToLocalTime& local);
// A share as a percentage: one decimal below 10 % ("4.5%"), whole numbers otherwise ("42%").
std::string format_percent(double fraction, char decimal = '.');
// A search snippet split into plain and matched parts; the host wraps matches in [[ and ]].
struct SnippetPart {
    std::string text;
    bool hit = false;
    bool operator==(const SnippetPart&) const = default;
};
std::vector<SnippetPart> snippet_parts(std::string_view snippet);
// The About page's details as plain text for the clipboard (app.version's result).
std::string about_text(const json& version);
std::string short_commit(const std::string& commit, size_t length = 8);
// Best human-readable name for the signed-in user, whatever shape the host sends (a string or an object).
std::string display_user(const json& user);

struct UsageSegment {
    std::string name;
    long long bytes = 0;
    double fraction = 0;  // share of the quota
};
// Bar segments of the storage categories: largest first, the rest beyond max_segments - 1 merged into "Other".
std::vector<UsageSegment> usage_segments(const json& categories, double max, size_t max_segments = 6);

}  // namespace wb::shell
