// Fuzz target for Mail Check (client/mail-calendar; add-knowledge-trust task 4.1): the value parser reads mail text from
// anyone. It must answer for any input, keep every place inside the text, and find each value of a text in that same text
// as evidence; findings are bounded and valid UTF-8.
#include "fuzz_main.h"
#include "knowledge/core.h"
#include "mail/grounding.h"

using namespace wb;
using namespace wb::mail::grounding;

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string text = knowledge::decode_text(std::string_view(reinterpret_cast<const char*>(data), size));
    const LocalOffset local = [](long long) { return 60; };
    for (const auto& v : values_of(text, local))
        if (v.begin >= text.size() || v.text.empty() || (!v.impossible && v.keys.empty())) __builtin_trap();
    (void)relative_dates(text, 1'790'000'000'000LL, local);
    (void)placeholders_of(text);

    Context c;
    c.account = "me@example.com";
    c.internal = [](const std::string& a) { return a.ends_with("@example.com"); };
    c.local = local;
    c.now = 1'790'000'000'000LL;
    Draft d;
    d.to = {"a@example.com"};
    d.body = text;
    Evidence own;
    own.text = text;
    own.at_ms = c.now;  // "tomorrow" in an undated text names no day
    own.user_words = true;
    own.standing = knowledge::Standing::strong;
    const auto r = check(d, {own}, c);
    if (r.findings.size() > kMaxFindings) __builtin_trap();
    for (const auto& f : r.findings) {
        (void)to_json(f).dump();  // throws on invalid UTF-8
        if (f.code == "unsupported") __builtin_trap();
    }
    (void)correction_text(check(d, {}, c).findings);
    if (const auto j = parse_json(text)) (void)check(draft_of(*j), {own}, c);
    return 0;
}
