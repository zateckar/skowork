#include "mail/grounding.h"

#include "base/strings.h"
#include "base/time.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <map>
#include <optional>

namespace wb::mail::grounding {
namespace {

using knowledge::Origin;
using knowledge::Standing;

bool digit(char c) { return c >= '0' && c <= '9'; }
bool alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || static_cast<unsigned char>(c) >= 0x80; }
bool alnum(char c) { return digit(c) || alpha(c); }
char ascii_lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }
char ascii_upper(char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; }
std::string to_upper_ascii(std::string s) {
    for (char& c : s) c = ascii_upper(c);
    return s;
}

// No-break and thin spaces become spaces, dashes become '-', and characters nobody sees are dropped, so that every
// notation has one form. Bytes keep no relation to the original text; values are reported as written here.
std::string plain(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        const auto b = static_cast<unsigned char>(s[i]);
        if (b == 0xc2 && i + 1 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0xa0) {
            out += ' ';
            ++i;
        } else if (b == 0xc2 && i + 1 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0xad) {  // soft hyphen
            ++i;
        } else if (b == 0xef && s.compare(i, 3, "\xef\xbb\xbf") == 0) {
            i += 2;
        } else if (b == 0xe2 && i + 2 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0x81 && static_cast<unsigned char>(s[i + 2]) >= 0xa0 &&
                   static_cast<unsigned char>(s[i + 2]) <= 0xaf) {  // U+2060 to U+206F
            i += 2;
        } else if (b == 0xe2 && i + 2 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0x80) {
            const auto c = static_cast<unsigned char>(s[i + 2]);
            if ((c >= 0x8b && c <= 0x8f) || (c >= 0xaa && c <= 0xae)) {  // zero-width and direction characters
            } else if ((c >= 0x80 && c <= 0x8a) || c == 0xaf) out += ' ';
            else if (c >= 0x90 && c <= 0x95) out += '-';
            else out.append(s.substr(i, 3));
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

int days_in(int y, int m) {
    constexpr std::array<int, 12> n{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
    return n[static_cast<size_t>(m - 1)];
}

std::string two(int v) {
    char b[8];
    std::snprintf(b, sizeof b, "%02d", v);
    return b;
}

// Month and weekday words are compared folded (lower case, without accents), by their stems.
struct Word {
    const char* stem;
    int value;
    bool exact;
};
constexpr Word kMonths[] = {
    {"january", 1, true}, {"jan", 1, true}, {"leden", 1, true}, {"ledna", 1, true}, {"lednu", 1, true}, {"januar", 1, true}, {"janner", 1, true},
    {"february", 2, true}, {"feb", 2, true}, {"unor", 2, false}, {"februar", 2, true},
    {"march", 3, true}, {"mar", 3, true}, {"brezen", 3, true}, {"brezna", 3, true}, {"breznu", 3, true}, {"marz", 3, true}, {"maerz", 3, true},
    {"april", 4, true}, {"apr", 4, true}, {"duben", 4, true}, {"dubna", 4, true}, {"dubnu", 4, true},
    {"may", 5, true}, {"kveten", 5, true}, {"kvetna", 5, true}, {"kvetnu", 5, true}, {"mai", 5, true},
    {"june", 6, true}, {"jun", 6, true}, {"cerven", 6, true}, {"cervna", 6, true}, {"cervnu", 6, true}, {"juni", 6, true},
    {"july", 7, true}, {"jul", 7, true}, {"cervenec", 7, true}, {"cervence", 7, true}, {"cervenci", 7, true}, {"juli", 7, true},
    {"august", 8, true}, {"aug", 8, true}, {"srpen", 8, true}, {"srpna", 8, true}, {"srpnu", 8, true},
    {"september", 9, true}, {"sep", 9, true}, {"sept", 9, true}, {"zari", 9, true},
    {"october", 10, true}, {"oct", 10, true}, {"rijen", 10, true}, {"rijna", 10, true}, {"rijnu", 10, true}, {"oktober", 10, true}, {"okt", 10, true},
    {"november", 11, true}, {"nov", 11, true}, {"listopad", 11, false},
    {"december", 12, true}, {"dec", 12, true}, {"prosinec", 12, true}, {"prosince", 12, true}, {"prosinci", 12, true}, {"dezember", 12, true}, {"dez", 12, true},
};
// Monday is 0.
constexpr Word kWeekdays[] = {
    {"monday", 0, true}, {"pondel", 0, false}, {"montag", 0, true},
    {"tuesday", 1, true}, {"utery", 1, true}, {"uterek", 1, true}, {"uterka", 1, true}, {"uterku", 1, true}, {"dienstag", 1, true},
    {"wednesday", 2, true}, {"streda", 2, true}, {"stredu", 2, true}, {"stredy", 2, true}, {"stredou", 2, true}, {"mittwoch", 2, true},
    {"thursday", 3, true}, {"ctvrtek", 3, true}, {"ctvrtka", 3, true}, {"ctvrtku", 3, true}, {"donnerstag", 3, true},
    {"friday", 4, true}, {"patek", 4, true}, {"patku", 4, true}, {"freitag", 4, true},
    {"saturday", 5, true}, {"sobota", 5, true}, {"sobotu", 5, true}, {"soboty", 5, true}, {"samstag", 5, true},
    {"sunday", 6, true}, {"nedele", 6, true}, {"nedeli", 6, true}, {"sonntag", 6, true},
};
constexpr Word kDays[] = {
    {"today", 0, true}, {"dnes", 0, true}, {"dneska", 0, true}, {"dnesku", 0, true}, {"heute", 0, true},
    {"tomorrow", 1, true}, {"zitra", 1, true}, {"zitrka", 1, true}, {"zitrku", 1, true}, {"morgen", 1, true},
    {"pozitri", 2, true}, {"ubermorgen", 2, true}, {"uebermorgen", 2, true},
    {"yesterday", -1, true}, {"vcera", -1, true}, {"gestern", -1, true},
};
template <size_t N>
std::optional<int> look_up(const Word (&words)[N], const std::string& folded) {
    for (const auto& w : words)
        if (w.exact ? folded == w.stem : folded.rfind(w.stem, 0) == 0) return w.value;
    return std::nullopt;
}

// "1500000" for "1500000.00"; no sign, no leading zeros.
std::string canonical(std::string whole, std::string fraction) {
    whole.erase(0, std::min(whole.find_first_not_of('0'), whole.size()));
    if (whole.empty()) whole = "0";
    while (!fraction.empty() && fraction.back() == '0') fraction.pop_back();
    return fraction.empty() ? whole : whole + "." + fraction;
}

// What a written number can mean, moved up by `power` tens ("1,5" and 6: 1500000).
std::vector<std::string> number_keys(const std::string& raw, int power) {
    std::vector<std::pair<std::string, std::string>> read;  // whole, fraction
    std::string digits, seps;
    for (const char c : raw) (digit(c) ? digits : seps) += c;
    const auto after_last = [&] {
        size_t n = 0;
        while (n < raw.size() && digit(raw[raw.size() - 1 - n])) ++n;
        return n;
    }();
    const char last = seps.empty() ? '\0' : seps.back();
    const bool decimal_mark = last == '.' || last == ',';
    const bool once = std::count(seps.begin(), seps.end(), last) == 1;
    const bool mixed = !seps.empty() && seps.find_first_not_of(last) != std::string::npos;
    if (decimal_mark && once && (mixed || after_last != 3)) {
        read.emplace_back(digits.substr(0, digits.size() - after_last), digits.substr(digits.size() - after_last));
    } else {
        read.emplace_back(digits, "");
        if (decimal_mark && once) read.emplace_back(digits.substr(0, digits.size() - after_last), digits.substr(digits.size() - after_last));
    }
    std::vector<std::string> out;
    for (auto& [whole, fraction] : read) {
        if (&whole != &read.front().first && fraction.find_first_not_of('0') == std::string::npos && power) continue;  // "45.000 tis."
        if (&whole != &read.front().first && !power) {  // 45.000 is 45000 or 45.000, never 45
            out.push_back("n:" + canonical(whole, "") + "." + fraction);
            continue;
        }
        for (int i = 0; i < power; ++i) {
            whole += fraction.empty() ? '0' : fraction.front();
            if (!fraction.empty()) fraction.erase(0, 1);
        }
        const std::string k = "n:" + canonical(whole, fraction);
        if (std::find(out.begin(), out.end(), k) == out.end()) out.push_back(k);
    }
    return out;
}

bool iban_checks(const std::string& s) {
    int r = 0;
    const std::string turned = s.substr(4) + s.substr(0, 4);
    for (const char c : turned) {
        const int v = digit(c) ? c - '0' : c - 'A' + 10;
        r = v > 9 ? (r * 100 + v) % 97 : (r * 10 + v) % 97;
    }
    return r == 1;
}

// The check digits of a domestic account number and of its prefix.
bool account_checks(const std::string& s) {
    constexpr std::array<int, 10> weight{1, 2, 4, 8, 5, 10, 9, 7, 3, 6};
    int sum = 0;
    for (size_t n = 0; n < s.size() && n < weight.size(); ++n) sum += (s[s.size() - 1 - n] - '0') * weight[n];
    return sum % 11 == 0;
}

class Scanner {
public:
    Scanner(std::string_view text, const LocalOffset& local) : s_(plain(text)), local_(local) {}

    std::vector<Value> run() {
        while (i_ < s_.size()) {
            const size_t before = i_;
            const bool start = i_ == 0 || !alnum(s_[i_ - 1]);
            if ((start && (link() || address() || iban())) || (digit(s_[i_]) && (digits(start)))) continue;
            if (start && alpha(s_[i_])) {
                if (month_first()) continue;
                while (i_ < s_.size() && alpha(s_[i_])) ++i_;
            }
            if (i_ == before) ++i_;
        }
        return std::move(out_);
    }

private:
    [[nodiscard]] char at(size_t p) const { return p < s_.size() ? s_[p] : '\0'; }
    [[nodiscard]] size_t skip_spaces(size_t p, size_t most = 1) const {
        for (size_t n = 0; n < most && at(p) == ' '; ++n) ++p;
        return p;
    }
    // A run of 1 to `most` digits at p, not followed by another digit; moves p behind it.
    std::optional<int> number(size_t& p, size_t least, size_t most) const {
        size_t n = 0;
        int v = 0;
        while (n < 9 && digit(at(p + n))) v = v * 10 + (at(p + n++) - '0');
        if (n < least || n > most || digit(at(p + n))) return std::nullopt;
        p += n;
        return v;
    }
    [[nodiscard]] std::string word(size_t p) const {
        size_t e = p;
        while (e < s_.size() && e - p < 40 && alpha(s_[e])) ++e;
        return s_.substr(p, e - p);
    }
    void emit(ValueKind kind, size_t end, std::vector<std::string> keys, bool impossible = false) {
        out_.push_back({kind, trim(s_.substr(i_, end - i_)), std::move(keys), impossible, i_});
    }

    static bool date_ok(int y, int m, int d) { return m >= 1 && m <= 12 && d >= 1 && d <= days_in(y ? y : 2024, m); }
    // The keys of a date. "d:Y" full date, "d:?" the day of a date without a year, "d:*" the day of any date.
    static std::vector<std::string> date_keys(int y, int m, int d) {
        const std::string md = two(m) + "-" + two(d);
        std::vector<std::string> k{"d:*" + md};
        if (y) k.push_back("d:Y" + std::to_string(y) + "-" + md);
        else k.push_back("d:?" + md);
        return k;
    }
    void date(int y, int m, int d, size_t end) { emit(ValueKind::date, end, date_keys(y, m, d), !date_ok(y, m, d)); }

    // `prefix` in lower case at p, whatever the case of the text.
    [[nodiscard]] bool starts(size_t p, std::string_view prefix) const {
        for (size_t n = 0; n < prefix.size(); ++n)
            if (ascii_lower(at(p + n)) != prefix[n]) return false;
        return true;
    }
    // pay.example.com/login or example.cz: what a mail program turns into a link although it has no scheme. Without a path
    // only common endings count, so that a file name is not a link.
    [[nodiscard]] bool bare_host(size_t p) const {
        const size_t from = p;
        size_t dot = 0;
        while (p - from < 200 && ((alnum(at(p)) && static_cast<unsigned char>(at(p)) < 0x80) || at(p) == '-' || (at(p) == '.' && p > from && at(p - 1) != '.'))) {
            if (at(p) == '.' && (alnum(at(p + 1)) && static_cast<unsigned char>(at(p + 1)) < 0x80)) dot = p;
            else if (at(p) == '.') break;
            ++p;
        }
        if (!dot || dot - from < 2 || at(p) == '@') return false;
        const std::string ending = s_.substr(dot + 1, p - dot - 1);
        if (ending.size() < 2 || ending.find_first_of("0123456789-") != std::string::npos) return false;
        if (at(p) == '/' && alnum(at(p + 1))) return true;
        const std::string low = to_lower(ending);
        if (ending != low && ending != to_upper_ascii(low)) return false;  // "end.At the same time"
        for (const char* tld : {"com", "org", "net", "eu", "cz", "sk", "de", "at", "ch", "pl", "hu", "uk", "fr", "it", "es", "nl", "be", "io", "info", "biz",
                                "ru", "cn", "app", "dev", "cloud", "online", "site", "shop", "top", "xyz", "link", "click", "me", "co", "us", "example"})
            if (low == tld) return true;
        return false;
    }

    bool link() {
        size_t p = i_;
        if (starts(p, "http://")) p += 7;
        else if (starts(p, "https://")) p += 8;
        else if (!starts(p, "www.") && !bare_host(p)) return false;
        const size_t host = p;
        while (p < s_.size() && static_cast<unsigned char>(s_[p]) > ' ' && std::string_view("<>\"'|\\").find(s_[p]) == std::string_view::npos) ++p;
        while (p > host && std::string_view(".,;:!?)]}*_").find(s_[p - 1]) != std::string_view::npos) --p;
        if (p == host) return false;
        std::string key = s_.substr(host, p - host);
        const size_t slash = key.find('/');
        key = to_lower(key.substr(0, slash)) + (slash == std::string::npos ? "" : key.substr(slash));
        if (key.rfind("www.", 0) == 0) key.erase(0, 4);
        while (!key.empty() && key.back() == '/') key.pop_back();
        emit(ValueKind::link, p, {"l:" + key});
        i_ = p;
        return true;
    }

    bool address() {
        size_t p = i_;
        const auto local_part = [&](char c) { return (alnum(c) && static_cast<unsigned char>(c) < 0x80) || std::string_view("._%+-'").find(c) != std::string_view::npos; };
        while (p < s_.size() && p - i_ < 100 && local_part(s_[p])) ++p;
        if (p == i_ || at(p) != '@') return false;
        size_t e = p + 1;
        while (e < s_.size() && e - p < 200 && ((alnum(s_[e]) && static_cast<unsigned char>(s_[e]) < 0x80) || s_[e] == '.' || s_[e] == '-')) ++e;
        while (e > p + 1 && (s_[e - 1] == '.' || s_[e - 1] == '-')) --e;
        if (s_.substr(p + 1, e - p - 1).find('.') == std::string::npos) return false;
        emit(ValueKind::address, e, {"a:" + to_lower(s_.substr(i_, e - i_))});
        i_ = e;
        return true;
    }

    bool iban() {
        const auto letter = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
        if (!letter(at(i_)) || !letter(at(i_ + 1)) || !digit(at(i_ + 2)) || !digit(at(i_ + 3))) return false;
        // The length of the countries most mail is about; there any case is read. Others need capitals.
        size_t length = 0;
        constexpr std::pair<const char*, size_t> kLengths[] = {{"CZ", 24}, {"SK", 24}, {"DE", 22}, {"AT", 20}, {"PL", 28}, {"HU", 28}, {"CH", 21},
                                                               {"GB", 22}, {"FR", 27}, {"IT", 27}, {"ES", 24}, {"NL", 18}, {"BE", 16}, {"LT", 20},
                                                               {"IE", 22}, {"LU", 20}, {"RO", 24}, {"BG", 22}, {"SI", 19}, {"HR", 21}, {"PT", 25}};
        for (const auto& [country, n] : kLengths)
            if (ascii_upper(at(i_)) == country[0] && ascii_upper(at(i_ + 1)) == country[1]) length = n;
        std::string joined, key;
        size_t p = i_, end = 0;
        while (p < s_.size() && joined.size() < (length ? length : 34)) {
            const char c = s_[p];
            if ((c == ' ' || c == '-' || c == '.') && !joined.empty() && alnum(s_[p - 1])) {
                ++p;
                continue;
            }
            if (!digit(c) && !(length ? letter(c) : c >= 'A' && c <= 'Z')) break;
            joined += ascii_upper(c);
            ++p;
            if ((length ? joined.size() == length : joined.size() >= 15) && !alnum(at(p)) && iban_checks(joined)) {
                end = p;
                key = joined;
            }
        }
        if (!end) return false;
        emit(ValueKind::account, end, {"c:" + key});
        i_ = end;
        return true;
    }

    // 19-2000145399/0800, the domestic account number, also with spaces around its marks.
    bool account() {
        size_t p = i_;
        std::string prefix, number;
        while (digit(at(p)) && prefix.size() < 11) prefix += s_[p++];
        if (at(skip_spaces(p, 2)) == '-' && prefix.size() <= 6) {
            p = skip_spaces(skip_spaces(p, 2) + 1, 2);
            while (digit(at(p)) && number.size() < 11) number += s_[p++];
            if (number.size() < 2) return false;
        } else {
            number.swap(prefix);
            if (number.size() < 6) return false;
        }
        p = skip_spaces(p, 2);
        if (number.size() > 10 || at(p) != '/') return false;
        p = skip_spaces(p + 1, 2);
        size_t q = p;
        const auto bank = this->number(q, 4, 4);
        if (!bank || alpha(at(q)) || !account_checks(prefix) || !account_checks(number)) return false;
        // 4500123456/2026 is a contract or an order; 2010 and 2020 are banks.
        if (*bank >= 1990 && *bank <= 2040 && *bank != 2010 && *bank != 2020) return false;
        emit(ValueKind::account, q, {"c:" + (prefix.empty() ? "" : prefix + "-") + number + "/" + s_.substr(p, 4)});
        i_ = q;
        return true;
    }

    // Behind a date: the clock time of an ISO moment, with its zone.
    bool iso_moment() {
        size_t p = i_;
        const auto y = number(p, 4, 4);
        if (!y || *y < 1900 || *y > 2200 || at(p) != '-') return false;
        ++p;
        const auto m = number(p, 1, 2);
        if (!m || *m < 1 || *m > 12 || at(p) != '-') return false;
        ++p;
        const auto d = number(p, 1, 2);
        if (!d || *d < 1 || *d > 31) return false;
        const size_t date_end = p;
        const bool clock = (at(p) == 'T' || at(p) == ' ') && digit(at(p + 1)) && digit(at(p + 2)) && at(p + 3) == ':';
        const size_t mark = out_.size();
        date(*y, *m, *d, date_end);
        i_ = date_end;
        if (!clock) return true;
        size_t t = p + 1;
        const auto h = number(t, 2, 2);
        ++t;
        const auto min = number(t, 2, 2);
        if (!h || !min || *h > 23 || *min > 59) return true;
        if (at(t) == ':' && digit(at(t + 1)) && digit(at(t + 2))) t += 3;
        if (at(t) == '.')
            for (++t; digit(at(t));) ++t;
        const bool zoned = at(t) == 'Z' || ((at(t) == '+' || at(t) == '-') && digit(at(t + 1)) && digit(at(t + 2)));
        i_ = p + 1;
        size_t end = t;
        if (at(t) == 'Z') ++end;
        else if (zoned) end += at(t + 3) == ':' ? 6 : 3;
        end = std::min(end, s_.size());
        time(*h, *min, end);
        if (zoned && local_ && date_ok(*y, *m, *d)) {
            // What a mail says is the local time of this moment, so the written time of another zone supports nothing. The
            // calendar gives an all-day event as midnight UTC: there the written day counts.
            if (const auto ms = parse_iso8601_ms(s_.substr(date_end - 10 < s_.size() ? date_end - 10 : 0, end - (date_end - 10)))) {
                const std::string there = iso8601_utc_ms(*ms + local_(*ms) * 60'000LL);
                const bool midnight = at(t) == 'Z' && *h == 0 && *min == 0;
                out_.resize(midnight ? mark + 1 : mark);
                if (!midnight) out_.push_back({ValueKind::date, there.substr(0, 10),
                                               date_keys(std::stoi(there.substr(0, 4)), std::stoi(there.substr(5, 2)), std::stoi(there.substr(8, 2))), false, i_});
                out_.push_back({ValueKind::time, there.substr(11, 5), {"t:" + there.substr(11, 5)}, false, i_});
            }
        }
        i_ = end;
        return true;
    }

    void time(int h, int m, size_t end) {
        std::vector<std::string> keys{"t:" + two(h) + ":" + two(m)};
        emit(ValueKind::time, end, std::move(keys));
    }

    // 15.3.2027, 15. 3. 2027, 15.3., 15/3/2027, 15-3-2027, 15. března 2027, 15 March, and ranges of days before them.
    bool day_first() {
        size_t p = i_;
        const auto d = number(p, 1, 2);
        if (!d || *d < 1 || *d > 31) return false;
        const size_t after_day = p;
        // A range: its first day takes the month and year of the second.
        {
            size_t q = at(p) == '.' ? p + 1 : p;
            q = skip_spaces(q);
            if (at(q) == '-') {
                q = skip_spaces(q + 1);
                const size_t second = q;
                if (const auto d2 = number(q, 1, 2); d2 && *d2 > *d && *d2 <= 31) {
                    const size_t mark = out_.size(), here = i_;
                    i_ = second;
                    if (day_first()) {
                        Value first = out_[mark];
                        first.text = s_.substr(here, after_day - here);
                        first.begin = here;
                        const std::string day = two(*d);
                        for (auto& k : first.keys) k.replace(k.size() - 2, 2, day);
                        out_.insert(out_.begin() + static_cast<std::ptrdiff_t>(mark), std::move(first));
                        return true;
                    }
                    i_ = here;
                }
            }
        }
        const char sep = at(p);
        if (sep == '.' || sep == '/' || sep == '-') {
            size_t q = p + 1;
            if (sep == '.') q = skip_spaces(q);
            const size_t month_at = q;
            if (const auto m = number(q, 1, 2)) {
                if (at(q) == sep) {
                    size_t r = q + 1;
                    if (sep == '.') r = skip_spaces(r);
                    if (const auto y = number(r, 4, 4); y && *y >= 1900 && *y <= 2200 && *m >= 1 && *m <= 12) {
                        date(*y, *m, *d, r);
                        i_ = r;
                        return true;
                    }
                    r = q + 1;
                    if (const auto y = number(r, 2, 2); y && *m >= 1 && *m <= 12 && !(sep == '.' && at(r) == '.') && (*d >= 10 || *m >= 10 || *y >= 20)) {
                        date(2000 + *y, *m, *d, r);
                        i_ = r;
                        return true;
                    }
                    if (sep == '.' && *m >= 1 && *m <= 12 && *d <= days_in(2024, *m) && !digit(at(q + 1))) {
                        date(0, *m, *d, q + 1);
                        // "3.4." at the end of a sentence may also be the number 3.4.
                        if (month_at == p + 1)
                            for (auto& k : number_keys(s_.substr(i_, q - i_), 0)) out_.back().keys.push_back(std::move(k));
                        i_ = q + 1;
                        return true;
                    }
                }
            }
        }
        // A month by name.
        size_t q = p;
        if (at(q) == '.') ++q;
        else if ((at(q) == 's' && at(q + 1) == 't') || (at(q) == 'n' && at(q + 1) == 'd') || (at(q) == 'r' && at(q + 1) == 'd') || (at(q) == 't' && at(q + 1) == 'h')) q += 2;
        q = skip_spaces(q, 2);
        if (at(q) == 'o' && at(q + 1) == 'f' && at(q + 2) == ' ') q += 3;
        const std::string w = word(q);
        const auto m = w.empty() || q == p ? std::nullopt : look_up(kMonths, fold_latin(w));
        if (!m) return false;
        size_t end = q + w.size(), r = end;
        if (at(r) == '.') ++r;
        if (at(r) == ',') ++r;
        r = skip_spaces(r, 2);
        int year = 0;
        if (const auto y = number(r, 4, 4); y && *y >= 1900 && *y <= 2200) {
            year = *y;
            end = r;
        }
        date(year, *m, *d, end);
        i_ = end;
        return true;
    }

    void month_of(int y, int m, size_t end) { emit(ValueKind::date, end, {"d:X" + two(m), "d:M" + std::to_string(y) + "-" + two(m)}); }

    // 3/2027
    bool month_year() {
        size_t p = i_;
        const auto m = number(p, 1, 2);
        if (!m || *m < 1 || *m > 12 || at(p) != '/') return false;
        ++p;
        const auto y = number(p, 4, 4);
        if (!y || *y < 1900 || *y > 2200 || at(p) == '/') return false;
        month_of(*y, *m, p);
        i_ = p;
        return true;
    }

    // March 15, 2027 and March 2027
    bool month_first() {
        const std::string w = word(i_);
        const auto m = look_up(kMonths, fold_latin(w));
        if (!m) return false;
        size_t p = i_ + w.size();
        if (at(p) == '.') ++p;
        p = skip_spaces(p, 2);
        if (size_t e = p; const auto y = number(e, 4, 4)) {
            if (*y < 1900 || *y > 2200) return false;
            month_of(*y, *m, e);
            i_ = e;
            return true;
        }
        const auto d = number(p, 1, 2);
        if (!d || *d < 1 || *d > 31 || at(p) == ':' || (at(p) == '.' && digit(at(p + 1)))) return false;
        if ((at(p) == 's' && at(p + 1) == 't') || (at(p) == 'n' && at(p + 1) == 'd') || (at(p) == 'r' && at(p + 1) == 'd') || (at(p) == 't' && at(p + 1) == 'h')) p += 2;
        size_t r = p, end = p;
        if (at(r) == ',') ++r;
        r = skip_spaces(r, 2);
        int year = 0;
        if (const auto y = number(r, 4, 4); y && *y >= 1900 && *y <= 2200) {
            year = *y;
            end = r;
        }
        date(year, *m, *d, end);
        i_ = end;
        return true;
    }

    // "am" behind a time is the English one, unless a German day follows: "12:30 am Dienstag".
    [[nodiscard]] bool morning(size_t p) const {
        if (fold_latin(word(p)) != "am") return false;
        const size_t next = skip_spaces(p + 2);
        if (next == p + 2) return true;
        if (digit(at(next))) return false;
        const std::string w = fold_latin(word(next));
        for (const char* day : {"montag", "dienstag", "mittwoch", "donnerstag", "freitag", "samstag", "sonntag", "morgen", "vormittag", "nachmittag", "abend",
                                "folgenden", "nachsten", "kommenden", "selben", "gleichen"})
            if (w == day) return false;
        return true;
    }
    // Behind the first time of a range: "-16 Uhr", " bis 16 Uhr", "-4 pm". Returns 1 for an hour word, 2 for pm, 3 for am;
    // `until` is the minute of the day the range ends.
    [[nodiscard]] int range_end(size_t p, int& until) const {
        p = skip_spaces(p);
        if (at(p) == '-') {
            p = skip_spaces(p + 1);
        } else {
            const std::string w = fold_latin(word(p));
            if (w != "bis" && w != "az" && w != "do" && w != "to" && w != "und" && w != "until") return 0;
            p = skip_spaces(p + word(p).size());
        }
        const auto h = number(p, 1, 2);
        if (!h) return 0;
        until = *h * 60;
        if ((at(p) == '.' || at(p) == ':') && digit(at(p + 1)) && digit(at(p + 2))) {
            until += (at(p + 1) - '0') * 10 + (at(p + 2) - '0');
            p += 3;
        }
        p = skip_spaces(p);
        const std::string w = fold_latin(word(p));
        if (w == "pm") {
            if (*h < 12) until += 12 * 60;
            return 2;
        }
        if (morning(p)) return 3;
        return w == "uhr" || w == "h" || w == "hod" || w == "hodin" || w == "hodine" ? 1 : 0;
    }

    // 14:30, 2:30 pm, 14.30 Uhr, 14 h, 2 pm, and the 14 of "14-16 Uhr"
    bool clock_time() {
        size_t p = i_;
        auto h = number(p, 1, 2);
        if (!h || *h > 24) return false;
        int min = 0;
        const bool colon = at(p) == ':', dot = at(p) == '.';
        if (colon || dot) {
            size_t q = p + 1;
            const auto m = number(q, 2, 2);
            if (!m || *m > 59 || (colon && at(q) == ':' && !digit(at(q + 1)))) return false;
            min = *m;
            p = q;
            if (colon && at(p) == ':' && digit(at(p + 1)) && digit(at(p + 2))) p += 3;
        }
        const size_t q = skip_spaces(p);
        const size_t raw = word(q).size();
        const std::string w = fold_latin(word(q));
        int until = 0;
        const int range = range_end(p, until);
        // "2-4 pm" starts at 14:00, "11:30-12:30 pm" at 11:30.
        const bool pm = (range == 2 && *h < 12 && (*h + 12) * 60 + min <= until) || w == "pm" || (w == "p" && at(q + 1) == '.' && (at(q + 2) == 'm' || at(q + 2) == 'M'));
        const bool am = range == 3 || morning(q) || (w == "a" && at(q + 1) == '.' && (at(q + 2) == 'm' || at(q + 2) == 'M'));
        const bool hour_word = w == "uhr" || w == "h" || w == "hod" || w == "hodin" || w == "hodine" || w == "hodinu";
        if (!colon && !pm && !am && !hour_word && !range) return false;
        if (pm && *h < 12) *h += 12;
        if (am && *h == 12) *h = 0;
        if (*h > 23) return false;
        size_t end = p;
        if (range) end = p;
        else if (pm || am) end = q + (raw == 1 ? 3 : raw);
        else if (hour_word) end = q + raw;
        time(*h, min, std::min(end, s_.size()));
        i_ = std::min(end, s_.size());
        return true;
    }

    bool digits(bool start) {
        if (start && (account() || iso_moment() || day_first() || month_year() || clock_time())) return true;
        // A number with its separators: a space only before a group of three.
        size_t p = i_;
        while (digit(at(p))) ++p;
        size_t groups = p - i_;
        while (true) {
            const char c = at(p);
            if (c != '.' && c != ',' && c != ' ' && c != '\'') break;
            size_t n = 0;
            while (digit(at(p + 1 + n))) ++n;
            if (n == 0) break;
            if ((c == ' ' || c == '\'') && (n != 3 || groups > 3)) break;
            groups = n;
            p += 1 + n;
        }
        std::string raw = s_.substr(i_, p - i_);
        size_t count = 0;
        for (const char c : raw) count += digit(c) ? 1 : 0;
        // Percent, currency and magnitude make a single digit worth checking.
        size_t q = skip_spaces(p);
        size_t end = p;
        bool amount = false;
        int power = 0;
        const char before = i_ ? s_[i_ - 1] : '\0', before2 = i_ > 1 ? s_[i_ - 2] : '\0';
        if (before == '$' || (before == ' ' && before2 == '$')) amount = true;
        if (i_ >= 3 && (s_.compare(i_ - 3, 3, "\xe2\x82\xac") == 0)) amount = true;
        const auto unit = [&](size_t from) {
            if (at(from) == '%' || at(from) == '$') return size_t{1};
            if (s_.compare(from, 3, "\xe2\x82\xac") == 0) return size_t{3};
            const std::string w = word(from);
            const std::string f = fold_latin(w);
            for (const char* u : {"percent", "procent", "procenta", "prozent", "kc", "czk", "eur", "euro", "eura", "usd", "gbp", "huf", "pln", "chf"})
                if (f == u) return w.size();
            return size_t{0};
        };
        const std::string w = word(q);
        const std::string f = fold_latin(w);
        const auto magnitude = [&]() -> int {
            if (q == p) return f == "k" ? 3 : 0;
            for (const char* u : {"tis", "tisic", "tisice", "thousand", "tausend", "tsd"})
                if (f == u) return 3;
            for (const char* u : {"mil", "mio", "milion", "miliony", "milionu", "million", "millions", "millionen"})
                if (f == u) return 6;
            for (const char* u : {"mld", "mrd", "miliarda", "miliardy", "miliard", "milliarde", "milliarden", "billion", "bn"})
                if (f == u) return 9;
            return 0;
        }();
        if (magnitude) {
            power = magnitude;
            amount = true;
            end = q + w.size();
            size_t r = end;
            if (at(r) == '.') ++r;
            r = skip_spaces(r);
            if (const size_t n = unit(r)) end = r + n;
        } else if (const size_t n = unit(q)) {
            amount = true;
            end = q + n;
        }
        if (count >= 2 || amount) {
            auto keys = number_keys(raw, power);
            // "ve 14.30" is a time in Czech and German.
            if (const size_t dot = raw.find('.'); !amount && (dot == 1 || dot == 2) && raw.size() == dot + 3 && digit(raw[dot + 1])) {
                const int h = std::stoi(raw.substr(0, dot)), m = std::stoi(raw.substr(dot + 1));
                if (h < 24 && m < 60) keys.push_back("t:" + two(h) + ":" + two(m));
            }
            emit(ValueKind::number, end, std::move(keys));
        }
        i_ = std::max(end, i_ + 1);
        return true;
    }

    std::string s_;
    const LocalOffset& local_;
    size_t i_ = 0;
    std::vector<Value> out_;
};

// What a value in evidence offers, beyond its own keys: "in 2027" and "in March" rest on 15.3.2027.
std::vector<std::string> offered(const Value& v) {
    std::vector<std::string> k = v.keys;
    if (v.kind != ValueKind::date) return k;
    for (const auto& x : v.keys) {
        const std::string rest = x.substr(std::min<size_t>(3, x.size()));
        if (x.rfind("d:Y", 0) == 0) {
            k.push_back("n:" + rest.substr(0, 4));
            k.push_back("d:M" + rest.substr(0, 7));
            k.push_back("d:X" + rest.substr(5, 2));
        } else if (x.rfind("d:?", 0) == 0) {
            k.push_back("d:X" + rest.substr(0, 2));
            k.push_back("d:N" + rest.substr(0, 2));
        } else if (x.rfind("d:M", 0) == 0) {
            k.push_back("n:" + rest.substr(0, 4));
        }
    }
    return k;
}
// What a value in the mail looks for. A date with a year must not rest on the same day or month of another year.
std::vector<std::string> wanted(const Value& v) {
    if (v.kind != ValueKind::date) return v.keys;
    std::vector<std::string> k;
    bool year = false;
    for (const auto& x : v.keys) year = year || x.rfind("d:Y", 0) == 0;
    for (const auto& x : v.keys) {
        if (x.rfind("d:*", 0) == 0) k.push_back(year ? "d:?" + x.substr(3) : x);
        else if (x.rfind("d:M", 0) == 0) k.insert(k.end(), {x, "d:N" + x.substr(8)});
        else if (x.rfind("d:?", 0) != 0 && x.rfind("d:X", 0) != 0) k.push_back(x);
    }
    return k;
}

// Words of time without a full value: "at 9", "on Thursday", "tomorrow", "in March".
struct Spoken {
    enum Kind { hour, weekday, day, month } kind = hour;
    size_t begin = 0, end = 0;
    int number = 0;      // the weekday (Monday 0), the days from today, the month
    bool placed = false; // behind a word like "on"
    bool sure = true;    // an hour that no counted thing follows
    std::vector<std::string> keys;
};
std::vector<Spoken> spoken_in(const std::string& s) {
    std::vector<Spoken> out;
    const auto one_of = [](const std::string& w, std::initializer_list<const char*> list) {
        return std::any_of(list.begin(), list.end(), [&](const char* x) { return w == x; });
    };
    const auto word_at = [&](size_t p) {
        size_t e = p;
        while (e < s.size() && e - p < 40 && alpha(s[e])) ++e;
        return s.substr(p, e - p);
    };
    // "at 9", "v 9", "um 9", "v 10-12": an hour without a unit. From 1 to 7 it may be the afternoon.
    const auto hours = [&](size_t p) {
        if (p + 1 >= s.size() || s[p] != ' ' || !digit(s[p + 1])) return;
        const size_t mark = out.size();
        for (++p;;) {
            size_t q = p;
            int h = 0;
            while (q < s.size() && digit(s[q]) && q - p < 3) h = h * 10 + (s[q++] - '0');
            if (q == p || q - p > 2 || h > 23 || (q < s.size() && (alnum(s[q]) || s[q] == ':' || s[q] == '%'))) break;
            if (q + 1 < s.size() && (s[q] == '.' || s[q] == ',' || s[q] == '/' || s[q] == ' ') && digit(s[q + 1])) break;
            Spoken v;
            v.begin = p;
            v.end = q;
            v.keys = {"t:" + two(h) + ":00"};
            if (h >= 1 && h <= 7) v.keys.push_back("t:" + two(h + 12) + ":00");
            out.push_back(std::move(v));
            if (q + 1 < s.size() && s[q] == '-' && digit(s[q + 1])) {
                p = q + 1;
                continue;
            }
            // "within 14 days" and "for 14 people" are no hours; another word leaves it open.
            const std::string next = q < s.size() && s[q] == ' ' ? fold_latin(word_at(q + 1)) : std::string{};
            const bool counted = one_of(next, {"dnu", "dni", "dny", "days", "day", "tage", "tagen", "tydnu", "tydny", "weeks", "wochen", "mesicu", "mesice", "months", "monate",
                                               "monaten", "let", "years", "jahre", "jahren", "lidi", "lidem", "osob", "people", "persons", "personen", "kusu", "ks", "pieces",
                                               "stuck", "minut", "minutes", "minuten", "pm", "uhr", "h", "hod", "hodin", "hodine", "eur", "euro", "kc", "czk", "usd", "procent", "percent", "prozent"});
            if (counted) out.resize(mark);
            else if (!next.empty() && !look_up(kDays, next) && !look_up(kWeekdays, next) && !one_of(next, {"a", "and", "und", "on", "am", "to", "do", "bis", "az", "nebo", "or", "oder"}))
                for (size_t n = mark; n < out.size(); ++n) out[n].sure = false;
            break;
        }
    };
    std::string before;  // the word directly before, folded
    for (size_t i = 0; i < s.size();) {
        if (!alpha(s[i])) {
            if (s[i] != ' ') before.clear();
            ++i;
            continue;
        }
        size_t e = i;
        while (e < s.size() && alpha(s[e])) ++e;
        const std::string raw = s.substr(i, std::min<size_t>(e - i, 40)), w = fold_latin(raw);
        const bool capital = raw[0] >= 'A' && raw[0] <= 'Z';
        const bool placed = one_of(before, {"on", "by", "v", "ve", "do", "od", "am", "bis", "until", "till", "from", "ab", "next", "this", "pristi", "tento", "tuto", "toto", "nachsten",
                                            "nachster", "kommenden", "diesen", "in", "im", "since", "seit"});
        if (e - i <= 24) {
            if (one_of(w, {"v", "ve", "od", "do", "at", "um", "from", "bis", "to", "until", "by", "ab", "around", "kolem", "gegen"})) hours(e);
            Spoken v;
            v.begin = i;
            v.end = e;
            v.placed = placed;
            size_t p = e;
            while (p < s.size() && p - e < 3 && (s[p] == '.' || s[p] == ',' || s[p] == ' ')) ++p;
            if (const auto n = look_up(kDays, w); n && !(w == "morgen" && capital)) {
                v.kind = Spoken::day;
                v.number = *n;
                out.push_back(v);
            } else if (const auto wd = look_up(kWeekdays, w)) {
                v.kind = Spoken::weekday;
                v.number = *wd;
                v.keys = {"w:" + std::to_string(*wd)};
                out.push_back(v);
            } else if (const auto m = look_up(kMonths, w); m && !(p < s.size() && digit(s[p])) && (capital || !one_of(w, {"may", "march", "mar", "jan", "dec", "sep"}))) {
                v.kind = Spoken::month;
                v.number = *m;
                v.keys = {"d:X" + two(*m), "d:N" + two(*m)};
                // "15. brezna" is a date.
                size_t b = i;
                while (b > 0 && (s[b - 1] == ' ' || s[b - 1] == '.')) --b;
                if (b == 0 || !digit(s[b - 1])) out.push_back(v);
            }
        }
        before = w;
        i = e;
    }
    return out;
}
// The days "on Thursday" can mean, seen from `day`: this week's and next week's are used loosely.
std::vector<long long> days_meant(const Spoken& v, long long day) {
    if (v.kind == Spoken::day) return {day + v.number};
    if (v.kind != Spoken::weekday) return {};
    const long long ahead = (v.number - weekday_mon0(day) + 7) % 7;
    std::vector<long long> out{day + ahead, day + ahead + 7};
    if (ahead) out.push_back(day + ahead - 7);
    return out;
}
std::vector<std::string> day_keys(long long day) {
    const std::string iso = iso8601_utc_ms(day * 86'400'000LL);
    return {"d:*" + iso.substr(5, 5), "d:Y" + iso.substr(0, 10)};
}

std::string key_name(std::string_view s) { return knowledge::normalize_name(s); }

// Whether the mail names the source: the author's surname or address, or the title.
bool names(const std::string& folded_mail, const Evidence& e) {
    const std::string padded = " " + folded_mail + " ";
    std::string name = e.author;
    if (const size_t p = name.find('<'); p != std::string::npos) name.resize(p);
    const std::string who = key_name(name);
    if (!who.empty()) {
        if (padded.find(" " + who + " ") != std::string::npos) return true;
        // The longest word, by its stem: Nováková, Novákové, Müllers.
        std::string longest;
        for (const auto& w : split(who, ' '))
            if (w.size() > longest.size()) longest = w;
        if (longest.size() >= 4 && padded.find(" " + longest.substr(0, std::max<size_t>(4, longest.size() - 1))) != std::string::npos) return true;
    }
    const std::string title = key_name(e.title);
    return title.size() >= 6 && padded.find(title) != std::string::npos;
}

std::string label(const Evidence& e) { return !e.author.empty() ? e.author : e.title; }

}  // namespace

bool operator==(const Finding& a, const Finding& b) { return a.code == b.code && a.value == b.value; }

std::vector<Value> values_of(std::string_view text, const LocalOffset& local) { return Scanner(text, local).run(); }

std::vector<Value> relative_dates(std::string_view text, long long at_ms, const LocalOffset& local) {
    std::vector<Value> out;
    if (!at_ms) return out;
    const long long day = day_index(at_ms, local ? local(at_ms) : 0);
    const std::string s = plain(text);
    for (const auto& v : spoken_in(s)) {
        const std::string word = s.substr(v.begin, v.end - v.begin);
        if (v.kind == Spoken::hour) out.push_back({ValueKind::time, word, v.keys, false, v.begin});
        for (const long long d : days_meant(v, day)) out.push_back({ValueKind::date, word, day_keys(d), false, 0});
    }
    return out;
}

std::vector<std::string> placeholders_of(std::string_view text) {
    std::vector<std::string> out;
    const auto add = [&](std::string v) {
        if (out.size() < 10 && std::find(out.begin(), out.end(), v) == out.end()) out.push_back(std::move(v));
    };
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '[' || c == '<' || (c == '{' && i + 1 < text.size() && text[i + 1] == '{')) {
            const char close = c == '[' ? ']' : c == '<' ? '>' : '}';
            const size_t in_reach = text.substr(i + 1, 60).find(close);
            if (in_reach == std::string_view::npos) continue;
            const size_t e = i + 1 + in_reach;
            const std::string_view in = text.substr(i + 1, e - i - 1);
            const bool letters = std::any_of(in.begin(), in.end(), [](char x) { return alpha(x); });
            // [1] is a reference, [text](link) a link, <a@b.c> and <https://...> are addresses.
            if (!letters || in.find('\n') != std::string_view::npos || (c == '[' && e + 1 < text.size() && text[e + 1] == '(') ||
                in.find('@') != std::string_view::npos || in.find("://") != std::string_view::npos)
                continue;
            add(std::string(text.substr(i, e - i + (c == '{' && e + 1 < text.size() && text[e + 1] == '}' ? 2 : 1))));
            i = e;
            continue;
        }
        if ((i == 0 || !alnum(text[i - 1])) && alpha(c)) {
            size_t e = i;
            while (e < text.size() && alpha(text[e])) ++e;
            const std::string_view w = text.substr(i, e - i);
            const bool xs = w.size() >= 2 && w.find_first_not_of('X') == std::string_view::npos;
            if (w == "TODO" || w == "TBD" || w == "TBC" || xs) add(std::string(w));
            i = e - 1;
        }
    }
    return out;
}

Draft draft_of(const json& args) {
    Draft d;
    if (!args.is_object()) return d;
    const auto list = [&](const char* key) {
        std::vector<std::string> out;
        if (const auto it = args.find(key); it != args.end()) {
            if (it->is_string()) out.push_back(it->get<std::string>());
            else if (it->is_array())
                for (const auto& x : *it)
                    if (x.is_string() && !trim(x.get<std::string>()).empty()) out.push_back(trim(x.get<std::string>()));
        }
        return out;
    };
    d.to = list("to");
    d.cc = list("cc");
    d.subject = jstr(args, "subject");
    d.body = jstr(args, "body");
    d.open_points = list("open_points");
    if (const auto it = args.find("basis"); it != args.end() && it->is_array())
        for (const auto& x : *it)
            if (x.is_object()) d.basis.push_back({jstr(x, "claim"), trim(jstr(x, "source"))});
    return d;
}

bool correctable(const Finding& f) {
    return f.code == "unsupported" || f.code == "unknown_source" || f.code == "set_aside" || f.code == "impossible" || f.code == "placeholder" ||
           f.code == "unnamed_source";
}

CheckResult check(const Draft& draft, const std::vector<Evidence>& evidence, const Context& ctx) {
    CheckResult r;
    std::set<std::string> reported;
    const auto add = [&](const char* code, const std::string& value, const std::string& source = {}) {
        Finding f{code, knowledge::safe_label(value, 200), knowledge::safe_label(source, 200)};
        if (reported.insert(f.code + "\n" + f.value).second) r.findings.push_back(std::move(f));
    };
    const auto inside = [&](const std::string& a) { return ctx.internal && ctx.internal(a); };
    std::set<std::string> receivers, outside;
    for (const auto* list : {&draft.to, &draft.cc})
        for (const auto& a : *list) {
            const std::string low = to_lower(trim(a));
            receivers.insert(low);
            if (!iequals(low, ctx.account) && !inside(low)) outside.insert(low);
        }

    // Every value the evidence holds, with the evidence that holds it.
    std::map<std::string, std::vector<size_t>> held;
    const auto hold = [&](const std::string& key, size_t i) {
        auto& v = held[key];
        if (v.empty() || v.back() != i) v.push_back(i);
    };
    for (size_t i = 0; i < evidence.size(); ++i) {
        for (const auto& v : values_of(evidence[i].text, ctx.local))
            for (const auto& k : offered(v)) hold(k, i);
        for (const auto& v : spoken_in(plain(evidence[i].text)))
            for (const auto& k : v.keys) hold(k, i);
        if (evidence[i].user_words || evidence[i].conversation)
            for (const auto& v : relative_dates(evidence[i].text, evidence[i].at_ms, ctx.local))
                for (const auto& k : offered(v)) hold(k, i);
    }
    // Today is known without a source.
    std::set<std::string> known;
    if (ctx.now)
        for (const auto& v : relative_dates("today", ctx.now, ctx.local)) {
            known.insert(v.keys.begin(), v.keys.end());
            known.insert("n:" + v.keys.back().substr(3, 4));
        }
    for (const auto& a : ctx.participants) known.insert("a:" + to_lower(a));
    known.insert("a:" + to_lower(ctx.account));

    const std::string mail = draft.subject + "\n" + draft.body;
    const std::string folded = key_name(mail);
    std::set<size_t> used;
    // What a value or a cited source rests on: reported once, by its best evidence.
    const auto judge = [&](const std::string& value, std::vector<size_t> by, bool payment) {
        // A claim that was set aside stays so in the text it was taken from.
        std::set<std::string> aside;
        std::string aside_label;
        for (const size_t i : by)
            if (evidence[i].standing == Standing::set_aside) {
                if (aside_label.empty()) aside_label = label(evidence[i]);
                if (!evidence[i].item.empty()) aside.insert(evidence[i].item);
            }
        const bool any_aside = std::any_of(by.begin(), by.end(), [&](size_t i) { return evidence[i].standing == Standing::set_aside; });
        std::erase_if(by, [&](size_t i) { return evidence[i].standing == Standing::set_aside || (!evidence[i].user_words && aside.count(evidence[i].item)); });
        if (by.empty()) {
            if (any_aside) add("set_aside", value, aside_label);
            return;
        }
        // The mail answers the person who said it.
        const auto to_its_author = [&](size_t i) { return evidence[i].conversation && receivers.count(evidence[i].from) > 0; };
        // Everybody outside who gets this mail has it already.
        const auto known_outside = [&](size_t i) {
            return evidence[i].conversation && std::all_of(outside.begin(), outside.end(), [&](const std::string& a) { return evidence[i].audience.count(a) > 0; });
        };
        const auto direct = [&](size_t i) { return evidence[i].user_words || evidence[i].conversation; };
        std::stable_sort(by.begin(), by.end(), [&](size_t a, size_t b) {
            if (evidence[a].standing != evidence[b].standing) return evidence[a].standing > evidence[b].standing;
            return direct(a) && !direct(b);
        });
        const Evidence& best = evidence[by.front()];
        used.insert(by.front());
        const bool user = std::any_of(by.begin(), by.end(), [&](size_t i) { return evidence[i].user_words; });
        const bool spoken = std::any_of(by.begin(), by.end(), to_its_author);
        if (payment && !user && best.standing != Standing::strong) return add("payment_details", value, label(best));
        if (user) return;
        if (best.disputed) add("disputed", value, label(best));
        if (best.standing == Standing::weak && !spoken) add("weak_source", value, label(best));
        // What only the organization knows would leave it. That somebody outside guessed the value is no reason to confirm it:
        // only the best evidence, or a mail of ours that already told them, counts.
        const auto told = [&](size_t i) { return known_outside(i) && (i == by.front() || evidence[i].standing >= Standing::usable); };
        if (!outside.empty() && knowledge::Origin::meeting <= best.origin && !best.shareable && std::none_of(by.begin(), by.end(), told))
            add("internal_information", value, label(best));
        if (ctx.unattended && best.standing == Standing::usable && !spoken && !names(folded, best)) add("unnamed_source", value, label(best));
    };

    const auto supporting = [&](const std::vector<std::string>& keys) {
        std::vector<size_t> by;
        for (const auto& k : keys)
            if (const auto it = held.find(k); it != held.end())
                for (const size_t i : it->second)
                    if (std::find(by.begin(), by.end(), i) == by.end()) by.push_back(i);
        return by;
    };
    const auto values = values_of(mail, ctx.local);
    const std::string flat = plain(mail);
    const auto spoken = spoken_in(flat);
    for (const auto& v : values) {
        ++r.values;
        if (v.impossible) {
            add("impossible", v.text);
            continue;
        }
        auto keys = wanted(v);
        if (v.kind == ValueKind::number)  // "at 14" is an hour, not a count
            for (const auto& w : spoken)
                if (w.kind == Spoken::hour && w.begin == v.begin) {
                    if (w.sure) keys.clear();
                    keys.insert(keys.end(), w.keys.begin(), w.keys.end());
                }
        if (std::any_of(keys.begin(), keys.end(), [&](const std::string& k) { return known.count(k) > 0; })) continue;
        auto by = supporting(keys);
        if (by.empty()) {
            add("unsupported", v.text);
            continue;
        }
        judge(v.text, std::move(by), v.kind == ValueKind::link || v.kind == ValueKind::account);
    }
    // "on Friday", "tomorrow", "in March": a day or a month the mail names without a date.
    if (ctx.now) {
        const long long today = day_index(ctx.now, ctx.local ? ctx.local(ctx.now) : 0);
        std::set<int> dated;  // the weekdays of the dates in the mail, which were compared above
        for (const auto& v : values)
            for (const auto& k : v.keys) {
                const bool year = k.rfind("d:Y", 0) == 0;
                if (!year && k.rfind("d:?", 0) != 0) continue;
                for (const long long back : {0LL, 365LL, -365LL}) {
                    const std::string y = iso8601_utc_ms((today + back) * 86'400'000LL).substr(0, 4);
                    if (const auto ms = parse_iso8601_ms((year ? k.substr(3) : y + "-" + k.substr(3)) + "T00:00:00Z")) dated.insert(static_cast<int>(weekday_mon0(*ms / 86'400'000LL)));
                }
            }
        for (const auto& v : spoken) {
            if (v.kind == Spoken::hour || (v.kind == Spoken::day && v.number <= 0) || (v.kind != Spoken::day && !v.placed)) continue;
            if (v.kind == Spoken::weekday && dated.count(v.number)) continue;
            std::vector<std::string> keys;
            if (v.kind == Spoken::month) keys = {"d:X" + two(v.number)};
            else {
                keys = v.keys;
                for (const long long d : days_meant(v, today)) keys.push_back(day_keys(d).back());
            }
            ++r.values;
            const std::string word = flat.substr(v.begin, v.end - v.begin);
            if (auto by = supporting(keys); by.empty()) add("unsupported", word);
            else judge(word, std::move(by), false);
        }
    }

    for (const auto& b : draft.basis) {
        const std::string want = key_name(b.source);
        std::vector<size_t> by;
        for (size_t i = 0; i < evidence.size(); ++i) {
            if (want == "user" && evidence[i].user_words) by.push_back(i);
            else
                for (const auto& id : evidence[i].ids)
                    if (!id.empty() && (id == b.source || (!want.empty() && key_name(id) == want))) {
                        by.push_back(i);
                        break;
                    }
        }
        // A claim set aside in a source says nothing about the other claims of that source.
        const bool others = std::any_of(by.begin(), by.end(), [&](size_t i) { return evidence[i].standing != Standing::set_aside; });
        if (others) {
            const std::string claim = key_name(b.claim);
            const auto claimed = values_of(b.claim, ctx.local);
            std::erase_if(by, [&](size_t i) {
                if (evidence[i].standing != Standing::set_aside) return false;
                const std::string bad = key_name(evidence[i].text);
                if (!claim.empty() && !bad.empty() && (claim.find(bad) != std::string::npos || bad.find(claim) != std::string::npos)) return false;
                for (const auto& v : claimed)
                    for (const auto& k : wanted(v))
                        if (const auto it = held.find(k); it != held.end() && std::find(it->second.begin(), it->second.end(), i) != it->second.end()) return false;
                return true;
            });
        }
        if (by.empty()) add("unknown_source", b.source.empty() ? b.claim : b.source);
        else judge(b.claim.empty() ? b.source : b.claim, std::move(by), false);
    }

    // "[EXTERNAL]" or "[Project X]" in the subject of a reply is a tag, not something to fill in.
    for (const auto& p : placeholders_of(draft.subject))
        if (std::none_of(evidence.begin(), evidence.end(), [&](const Evidence& e) { return (e.conversation || e.user_words) && e.text.find(p) != std::string::npos; }))
            add("placeholder", p);
    for (const auto& p : placeholders_of(draft.body)) add("placeholder", p);
    for (const auto& p : draft.open_points) add("open_point", p);

    std::set<std::string> said;  // addresses the user wrote
    for (const auto& e : evidence)
        if (e.user_words)
            for (const auto& v : values_of(e.text))
                if (v.kind == ValueKind::address) said.insert(v.keys.front().substr(2));
    for (const auto* list : {&draft.to, &draft.cc})
        for (const auto& a : *list) {
            const std::string low = to_lower(trim(a));
            if (ctx.participants.count(low) || said.count(low) || iequals(low, ctx.account)) continue;
            // Without the user watching, a colleague nobody in the conversation named is one recipient too many as well.
            if (!inside(a) || ctx.unattended) add("recipient", a);
        }

    // The most serious first, so that a long list never hides them.
    const auto rank = [](const Finding& f) {
        int n = 0;
        for (const char* code : {"recipient", "payment_details", "internal_information", "set_aside", "open_point"}) {
            if (f.code == code) return n;
            ++n;
        }
        return n;
    };
    std::stable_sort(r.findings.begin(), r.findings.end(), [&](const Finding& a, const Finding& b) { return rank(a) < rank(b); });
    if (r.findings.size() > kMaxFindings) {
        r.omitted = static_cast<int>(r.findings.size() - kMaxFindings);
        r.findings.resize(kMaxFindings);
    }
    r.used.assign(used.begin(), used.end());
    std::stable_sort(r.used.begin(), r.used.end(), [&](size_t a, size_t b) { return evidence[a].standing > evidence[b].standing; });
    return r;
}

json to_json(const Finding& f) {
    json j = {{"code", f.code}, {"value", f.value}};
    if (!f.source.empty()) j["source"] = f.source;
    return j;
}

std::string correction_text(const std::vector<Finding>& findings) {
    std::string s =
        "The mail was not sent. The client compared it with the evidence of this Thread and found the points below. Check each "
        "one with a tool, correct or remove it, or list it in open_points when it cannot be confirmed; then call the tool again. "
        "This is the only correction: the user sees the next version with whatever remains.\n";
    for (const auto& f : findings) {
        if (!correctable(f)) continue;
        const std::string v = json(f.value).dump(-1, ' ', false, json::error_handler_t::replace);
        const std::string by = f.source.empty() ? std::string{} : " (" + f.source + ")";
        if (f.code == "unsupported") s += "- " + v + " is in no evidence.\n";
        else if (f.code == "unknown_source") s += "- The source " + v + " was not returned by any tool here.\n";
        else if (f.code == "set_aside") s += "- " + v + " rests on a claim that was set aside as impossible" + by + ".\n";
        else if (f.code == "impossible") s += "- " + v + " is not a date in the calendar.\n";
        else if (f.code == "placeholder") s += "- The placeholder " + v + " is still in the text.\n";
        else if (f.code == "unnamed_source") s += "- " + v + " comes from one source" + by + "; name it in the mail.\n";
    }
    return s;
}

}  // namespace wb::mail::grounding
