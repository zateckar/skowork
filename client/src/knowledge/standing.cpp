#include "knowledge/standing.h"

#include "base/strings.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <utility>

namespace wb::knowledge {
namespace {

std::string domain_of(std::string_view address) {
    const size_t at = address.rfind('@');
    if (at == std::string_view::npos || at + 1 >= address.size()) return {};
    std::string d = to_lower(trim(address.substr(at + 1)));
    while (!d.empty() && (d.back() == '.' || d.back() == '>')) d.pop_back();
    return d;
}

bool in_domain(const std::string& domain, std::string rule) {
    rule = to_lower(trim(rule));
    if (!rule.empty() && rule[0] == '@') rule.erase(0, 1);
    if (domain.empty() || rule.empty()) return false;
    if (domain == rule) return true;
    return domain.size() > rule.size() + 1 && domain.compare(domain.size() - rule.size(), rule.size(), rule) == 0 &&
           domain[domain.size() - rule.size() - 1] == '.';
}

bool digit(char c) { return c >= '0' && c <= '9'; }

bool real_date(int y, int m, int d) {
    if (y < 1 || m < 1 || m > 12 || d < 1) return false;
    static constexpr int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    return d <= days[m - 1] + (m == 2 && leap ? 1 : 0);
}

// Reads 1 to `most` digits at `i`; returns -1 when there is none or more follow.
int number_at(std::string_view s, size_t& i, int most) {
    int v = 0, n = 0;
    while (i < s.size() && digit(s[i])) {
        if (++n > most) return -1;
        v = v * 10 + (s[i] - '0');
        ++i;
    }
    return n ? v : -1;
}

// Whether the text names a date that is not in the calendar. Only complete dates with a plausible year and month field
// count, so version numbers, IP addresses and section numbers do not.
bool names_impossible_date(std::string_view s) {
    for (size_t i = 0; i < s.size(); ++i) {
        if (!digit(s[i]) || (i > 0 && (digit(s[i - 1]) || s[i - 1] == '.' || s[i - 1] == '-' || s[i - 1] == '/'))) continue;
        // yyyy-mm-dd
        size_t p = i;
        const int year = number_at(s, p, 4);
        if (year >= 1900 && year <= 2200 && p - i == 4 && p < s.size() && s[p] == '-') {
            ++p;
            const size_t ms = p;
            const int m = number_at(s, p, 2);
            if (m >= 0 && p - ms == 2 && p < s.size() && s[p] == '-') {
                ++p;
                const size_t ds = p;
                const int d = number_at(s, p, 2);
                if (d >= 0 && p - ds == 2 && (p >= s.size() || (!digit(s[p]) && s[p] != '-')) && !real_date(year, m, d)) return true;
            }
            continue;
        }
        // d.m.yyyy, also with a space after each dot
        p = i;
        const int d = number_at(s, p, 2);
        if (d < 0 || p >= s.size() || s[p] != '.') continue;
        ++p;
        while (p < s.size() && s[p] == ' ') ++p;
        const int m = number_at(s, p, 2);
        if (m < 0 || p >= s.size() || s[p] != '.') continue;
        ++p;
        while (p < s.size() && s[p] == ' ') ++p;
        const size_t ys = p;
        const int y = number_at(s, p, 4);
        if (y >= 1900 && y <= 2200 && p - ys == 4 && (p + 1 >= s.size() || s[p] != '.' || !digit(s[p + 1])) && !real_date(y, m, d))
            return true;
    }
    return false;
}

Standing base_standing(Origin o) {
    switch (o) {
    case Origin::user_stated:
    case Origin::user:
    case Origin::directory: return Standing::strong;
    case Origin::colleague:
    case Origin::document:
    case Origin::meeting: return Standing::usable;
    case Origin::external:
    case Origin::assistant:
    case Origin::unknown: break;
    }
    return Standing::weak;
}

const char* origin_reason(Origin o) {
    switch (o) {
    case Origin::user_stated: return "user_stated";
    case Origin::user: return "own_message";
    case Origin::directory: return "directory";
    case Origin::colleague:
    case Origin::document:
    case Origin::meeting: return "one_source";
    case Origin::external: return "outside";
    case Origin::assistant: return "skowork";
    case Origin::unknown: break;
    }
    return "unknown_origin";
}

bool corroborates(Origin o) { return o == Origin::colleague || o == Origin::document || o == Origin::meeting; }
// The user's own words and the directory do not need a rating and do not age.
bool keeps_base(Origin o) { return o == Origin::user_stated || o == Origin::user || o == Origin::directory; }

bool old(long long at_ms, long long now_ms) {
    return at_ms > 0 && now_ms - at_ms > static_cast<long long>(kOldEvidenceDays) * 86'400'000LL;
}

// Steps 2, 4 and 5 for one support, with its reasons.
std::pair<Standing, std::vector<std::string>> stand_alone(const Support& s, long long now_ms) {
    std::vector<std::string> why{origin_reason(s.origin)};
    Standing out = base_standing(s.origin);
    const auto cap = [&](Standing most, const char* reason) {
        if (out > most) out = most;
        why.emplace_back(reason);
    };
    if (s.validity == Validity::unchecked && !keeps_base(s.origin)) cap(Standing::usable, "unchecked");
    if (old(s.at_ms, now_ms) && !keeps_base(s.origin)) cap(Standing::usable, "old");
    if (s.validity == Validity::tentative) cap(Standing::weak, "tentative");
    if (s.ended) cap(Standing::weak, "ended");
    return {out, std::move(why)};
}

}  // namespace

const char* to_string(Origin o) {
    switch (o) {
    case Origin::unknown: return "unknown";
    case Origin::assistant: return "assistant";
    case Origin::external: return "external";
    case Origin::meeting: return "meeting";
    case Origin::document: return "document";
    case Origin::colleague: return "colleague";
    case Origin::directory: return "directory";
    case Origin::user: return "user";
    case Origin::user_stated: return "user_stated";
    }
    return "unknown";
}

const char* to_string(Validity v) {
    switch (v) {
    case Validity::unchecked: return "unchecked";
    case Validity::decided: return "decided";
    case Validity::stated: return "stated";
    case Validity::tentative: return "tentative";
    case Validity::implausible: return "implausible";
    }
    return "unchecked";
}

const char* to_string(Standing s) {
    switch (s) {
    case Standing::set_aside: return "set_aside";
    case Standing::weak: return "weak";
    case Standing::usable: return "usable";
    case Standing::strong: return "strong";
    }
    return "weak";
}

Origin origin_of(const SourceContext& c, std::string_view section) {
    if (c.source.empty() || c.junk) return Origin::unknown;
    if (c.written_by == "skowork") return Origin::assistant;
    if (c.source == "threads") return section == "User" ? Origin::user : Origin::assistant;
    if (c.written_by == "skowork_approved") return Origin::colleague;
    if (c.own_message) return Origin::user;
    if (c.source == "files") return Origin::document;
    if (c.source == "meetings") return Origin::meeting;
    if (c.source == "team") return Origin::colleague;
    if (c.source != "mail" && c.source != "calendar" && c.source != "teams" && c.source != "notes") return Origin::unknown;
    // organization_sender: a context stored before add-knowledge-trust, until its correction (D13).
    if (c.author_internal == "yes" || (c.author_internal.empty() && c.organization_sender)) return Origin::colleague;
    if (c.author_internal == "no") return Origin::external;
    // Nothing says who wrote it: an old note may be a copy of someone's mail.
    return c.source != "notes" && !c.author.empty() ? Origin::external : Origin::unknown;
}

bool internal_address(std::string_view address, std::string_view user_address, const std::vector<std::string>& domains) {
    const std::string a = to_lower(trim(address));
    // An Exchange address has no '@'; "/o=x@evil.example" is an ordinary address that looks like one.
    if (a.rfind("/o=", 0) == 0 && a.find('@') == std::string::npos) return true;
    const std::string domain = domain_of(a);
    if (domain.empty()) return false;
    if (in_domain(domain, domain_of(user_address))) return true;
    return std::any_of(domains.begin(), domains.end(), [&](const std::string& d) { return in_domain(domain, d); });
}

bool automated_address(std::string_view address) {
    std::string local = to_lower(trim(address));
    local = local.substr(0, local.find('@'));
    std::string plain;
    for (char c : local)
        if (c != '-' && c != '_' && c != '.') plain.push_back(c);
    for (const char* w : {"noreply", "donotreply", "mailerdaemon", "postmaster", "bounce", "neodpovidat", "nichtantworten"})
        if (plain.find(w) != std::string::npos) return true;
    return false;
}

std::string safe_label(std::string_view text, size_t max_bytes) {
    std::string out;
    bool space = false;
    const auto add = [&](std::string_view s) {
        if (space && !out.empty()) out.push_back(' ');
        space = false;
        out.append(s);
    };
    for (size_t i = 0; i < text.size();) {
        const auto b = static_cast<unsigned char>(text[i]);
        if (b < 0x20 || b == 0x7f || b == ' ') {
            space = true;
            ++i;
            continue;
        }
        const size_t n = b < 0x80 ? 1 : b >= 0xf0 ? 4 : b >= 0xe0 ? 3 : 2;
        const std::string_view ch = text.substr(i, n);
        i += ch.size();
        if (ch.size() == 2 && b == 0xc2 && static_cast<unsigned char>(ch[1]) <= 0xa0) {  // C1 controls, no-break space
            space = true;
            continue;
        }
        if (ch.size() == 3 && b == 0xe2) {
            const auto c1 = static_cast<unsigned char>(ch[1]), c2 = static_cast<unsigned char>(ch[2]);
            // U+200B to U+200F, U+202A to U+202E, U+2060 to U+206F; U+2028 and U+2029 are line breaks.
            if ((c1 == 0x80 && ((c2 >= 0x8b && c2 <= 0x8f) || (c2 >= 0xaa && c2 <= 0xae))) || (c1 == 0x81 && c2 >= 0xa0 && c2 <= 0xaf)) continue;
            if (c1 == 0x80 && (c2 == 0xa8 || c2 == 0xa9)) {
                space = true;
                continue;
            }
        }
        if (ch == "\xef\xbb\xbf") continue;  // U+FEFF
        add(ch);
    }
    return out.size() > max_bytes ? utf8_truncate(out, max_bytes) : out;
}

std::string author_label(const SourceContext& c) {
    const std::string name = safe_label(c.author), address = safe_label(c.author_address);
    if (c.author_internal == "yes" || address.empty() || name == address) return name.empty() ? address : name;
    return name.empty() ? address : name + " <" + address + ">";
}

Validity parse_validity(std::string_view word) {
    const std::string w = to_lower(trim(word));
    if (w == "decided") return Validity::decided;
    if (w == "stated") return Validity::stated;
    if (w == "tentative") return Validity::tentative;
    if (w == "implausible") return Validity::implausible;
    return Validity::unchecked;
}

std::string claim_defect(std::string_view statement, std::string_view valid_from, std::string_view valid_to) {
    if (names_impossible_date(statement) || names_impossible_date(valid_from) || names_impossible_date(valid_to)) return "impossible_date";
    if (valid_from.size() == 10 && valid_to.size() == 10 && valid_to < valid_from) return "ends_before_start";
    return {};
}

Assessment assess(const std::vector<Support>& supports, long long now_ms, std::optional<Standing> disputed_by) {
    Assessment out;
    bool any = false;
    const std::vector<Support>& kept = supports;
    std::vector<bool> counts(kept.size(), true);
    for (size_t i = 0; i < kept.size(); ++i) {
        if (kept[i].validity != Validity::implausible) continue;
        // What the user stated is the user's to correct: it is returned with a note, never set aside.
        if (kept[i].origin != Origin::user_stated) counts[i] = false;
    }
    for (size_t i = 0; i < kept.size(); ++i) {
        if (!counts[i]) continue;
        auto [standing, why] = stand_alone(kept[i], now_ms);
        const bool better = !any || standing > out.standing || (standing == out.standing && kept[i].origin > out.origin);
        if (better) {
            out.standing = standing;
            out.origin = kept[i].origin;
            out.support = i;
            out.reasons = std::move(why);
        }
        any = true;
    }
    if (!any) {
        // Everything said for it is nonsense, or nothing is known.
        out.standing = supports.empty() ? Standing::weak : Standing::set_aside;
        if (!supports.empty()) {
            const auto best = std::max_element(supports.begin(), supports.end(),
                                               [](const Support& a, const Support& b) { return a.origin < b.origin; });
            out.origin = best->origin;
            out.support = static_cast<size_t>(best - supports.begin());
        }
        out.reasons = {supports.empty() ? "unknown_origin" : "implausible"};
        return out;
    }
    // Independent Support: different authors, different items and different text, each checked, current and internal.
    std::set<std::string> authors;
    std::vector<std::string> texts;
    // One text inside another is a copy of it: a forward, or an answer that quotes the claim.
    const auto copied = [&](const std::string& text) {
        return std::any_of(texts.begin(), texts.end(), [&](const std::string& t) {
            const std::string &a = t.size() < text.size() ? t : text, &b = t.size() < text.size() ? text : t;
            return a == b || (a.size() >= 40 && b.find(a) != std::string::npos);
        });
    };
    std::set<long long> items;
    for (size_t i = 0; i < kept.size(); ++i) {
        const auto& s = kept[i];
        if (!counts[i] || !corroborates(s.origin) || s.by_skowork || s.ended || old(s.at_ms, now_ms)) continue;
        if (s.validity != Validity::decided && s.validity != Validity::stated) continue;
        const std::string author = to_lower(trim(s.author)), text = normalize_name(s.text);
        if (author.empty() || authors.count(author) || items.count(s.item_id) || (!text.empty() && copied(text))) continue;
        authors.insert(author);
        items.insert(s.item_id);
        if (!text.empty()) texts.push_back(text);
    }
    out.sources = static_cast<int>(authors.size());
    if (out.standing == Standing::usable && out.sources >= 2) {
        out.standing = Standing::strong;
        out.reasons = {"sources_agree"};
    }
    if (disputed_by && *disputed_by >= out.standing) {
        out.standing = Standing::weak;
        out.reasons.emplace_back("disputed");
    } else if (disputed_by && *disputed_by != Standing::set_aside) {
        out.reasons.emplace_back("disputed");
    }
    return out;
}

Assessment assess_passage(Origin origin, const std::vector<Validity>& claims, long long at_ms, long long now_ms) {
    Support s;
    s.origin = origin;
    s.at_ms = at_ms;
    // A passage is as good as the best of its claims that makes sense; without one it is judged by its origin alone.
    bool good = false, tentative = false;
    for (const Validity v : claims) {
        good = good || v == Validity::decided || v == Validity::stated;
        tentative = tentative || v == Validity::tentative;
    }
    s.validity = good ? Validity::stated : tentative && !keeps_base(origin) ? Validity::tentative : Validity::unchecked;
    return assess({s}, now_ms);
}

double standing_factor(Standing s) {
    switch (s) {
    case Standing::strong: return 1.1;
    case Standing::usable: return 1.0;
    case Standing::weak: return 0.85;
    case Standing::set_aside: break;
    }
    return 0.5;
}

}  // namespace wb::knowledge
