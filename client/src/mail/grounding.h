// Mail Check (client/mail-calendar; add-knowledge-trust design D10): compares a mail with the evidence the client
// collected and reports what the evidence does not carry. Pure functions, no I/O. The check proves that a value or a
// source exists in the evidence, never that a conclusion is right, and nothing here can allow a call.
#pragma once

#include "base/json.h"
#include "knowledge/standing.h"

#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace wb::mail::grounding {

// ---- Values -----------------------------------------------------------------------------------------------------------

enum class ValueKind { date, time, number, address, link, account };

// A checkable value in a text, as written, with the normalised forms it can stand for ("45.000" is 45000 or 45).
struct Value {
    ValueKind kind = ValueKind::number;
    std::string text;
    std::vector<std::string> keys;
    bool impossible = false;  // a date that is not in the calendar
    size_t begin = 0;         // its place in the text, for the same value written twice
};

// Local time minus UTC, in minutes, at a moment (Unix ms).
using LocalOffset = std::function<int(long long)>;

// The dates, times, amounts, percentages, numbers of two or more digits, mail addresses, links and account numbers of a
// text, in en, cs and de notation. A UTC date and time also stands for the local one. Linear in the text.
std::vector<Value> values_of(std::string_view text, const LocalOffset& local = {});
// Dates and hours that a person's loose words mean ("tomorrow", "ve čtvrtek", "nächsten Montag", "v 9"), seen from `at_ms`.
std::vector<Value> relative_dates(std::string_view text, long long at_ms, const LocalOffset& local = {});
// "[name]", "<date>", "{{x}}", TODO, TBD or XX left in a text.
std::vector<std::string> placeholders_of(std::string_view text);

// ---- Evidence ---------------------------------------------------------------------------------------------------------

struct Evidence {
    std::vector<std::string> ids;  // what a basis may cite: the item's id, ref, title
    std::string title;             // how a finding names it
    std::string author;            // name, or name <address> for an outside author
    knowledge::Standing standing = knowledge::Standing::weak;
    knowledge::Origin origin = knowledge::Origin::unknown;
    bool user_words = false;    // the user wrote or said it in the Thread
    bool conversation = false;  // the answered mail or another mail of its conversation
    std::string from;                // lower-case address of the author of a mail
    std::set<std::string> audience;  // lower-case addresses of a mail's author and recipients
    bool disputed = false;
    bool shareable = false;  // made to be told to others: free times
    std::string item;        // the stored item it was taken from; a claim set aside there takes its passage with it
    std::string decision;    // the choice the user picked, with the question: a decision, never evidence for its figures
    std::string text;
    long long at_ms = 0;
};

struct Draft {
    std::vector<std::string> to, cc;
    std::string subject, body;
    struct Basis {
        std::string claim, source;
    };
    std::vector<Basis> basis;
    std::vector<std::string> open_points;
};
// The arguments of a mail.send or mail.draft call; missing and wrong-typed fields are empty.
Draft draft_of(const json& args);

struct Context {
    std::string account;                              // the user's own address
    std::set<std::string> participants;               // lower-case addresses of the answered mail and its conversation
    std::function<bool(const std::string&)> internal; // an address inside the organization
    LocalOffset local;
    long long now = 0;
    bool unattended = false;  // stricter: every recipient from the conversation or the user, every usable source named
};

struct Finding {
    // unsupported, weak_source, unknown_source, set_aside, disputed, impossible, placeholder, open_point, recipient,
    // internal_information, payment_details; unattended only: unnamed_source.
    std::string code;
    std::string value;   // what in the mail it is about
    std::string source;  // the author or title of the evidence, when there is one
};
bool operator==(const Finding& a, const Finding& b);
// The agent can correct these without the user (Findings Before Approval).
bool correctable(const Finding& f);

struct CheckResult {
    std::vector<Finding> findings;  // at most kMaxFindings, the most serious first
    int omitted = 0;                // findings beyond that
    std::vector<size_t> used;       // the evidence the mail rests on, best Standing first
    int values = 0;                 // values compared
};
inline constexpr size_t kMaxFindings = 20;

CheckResult check(const Draft& draft, const std::vector<Evidence>& evidence, const Context& context);

json to_json(const Finding& f);
// What the agent is told about correctable findings, one line each.
std::string correction_text(const std::vector<Finding>& findings);

}  // namespace wb::mail::grounding
