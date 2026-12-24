// Knowledge origin, claim validity and Standing (client/knowledge-graph; add-knowledge-trust design D1 to D3). Pure
// functions over metadata the client derived: nothing here reads an origin, an author or a confirmation from the text of
// a passage, so text can never raise its own Standing. A Standing is never a permission.
#pragma once

#include "knowledge/core.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wb::knowledge {

// ---- Origin (D1) ------------------------------------------------------------------------------------------------------

// Who a passage or fact comes from, least reliable first: the order is used for items with several authors.
enum class Origin { unknown, assistant, external, meeting, document, colleague, directory, user, user_stated };
// unknown, assistant, external, meeting, document, colleague, directory, user, user_stated.
const char* to_string(Origin o);

// The origin of a passage. `section` is the heading the client gave the passage: a Thread passage holds the turns of one
// speaker, and its heading is that speaker ("User" or "Skowork"). Other Sources ignore it.
Origin origin_of(const SourceContext& context, std::string_view section = {});
// Whether an address is inside the organization: the domain of `user_address` or a subdomain of it, a listed domain or a
// subdomain of one, or an Exchange directory name (/O=...), which no outside sender has.
bool internal_address(std::string_view address, std::string_view user_address, const std::vector<std::string>& domains);
// A sender that is a system, not a person (noreply@, mailer-daemon@, ...).
bool automated_address(std::string_view address);
// A display name or subject for a model or a Tool result: one line, without control, zero-width and direction
// characters, at most `max_bytes` bytes.
std::string safe_label(std::string_view text, size_t max_bytes = 200);
// How a result names the author: the name, with the address for anyone not known to be inside the organization.
std::string author_label(const SourceContext& context);

// ---- Validity (D2) ----------------------------------------------------------------------------------------------------

enum class Validity { unchecked, decided, stated, tentative, implausible };
const char* to_string(Validity v);
// A word of the model or the store; anything unknown or missing is unchecked, never valid.
Validity parse_validity(std::string_view word);
// What makes a claim impossible whoever made it: "impossible_date" (a date that is not in the calendar, in the statement
// as 2027-02-30 or 30.2.2027, or as a validity date) or "ends_before_start". Empty when nothing is wrong.
std::string claim_defect(std::string_view statement, std::string_view valid_from = {}, std::string_view valid_to = {});

// ---- Standing (D3) ----------------------------------------------------------------------------------------------------

enum class Standing { set_aside, weak, usable, strong };
const char* to_string(Standing s);  // set_aside, weak, usable, strong

inline constexpr int kOldEvidenceDays = 365;

// One passage that supports a claim.
struct Support {
    Origin origin = Origin::unknown;
    Validity validity = Validity::unchecked;
    std::string author;      // the author's address, or name; for a document its item. Compared to tell sources apart.
    long long item_id = 0;
    std::string text;        // the claim as this passage states it (its excerpt); a copy is not a second source
    bool by_skowork = false; // mail Skowork wrote, also when the user approved it: never counts as a second source
    bool ended = false;      // past its end date
    long long at_ms = 0;     // the passage's date; 0: unknown
};

struct Assessment {
    Standing standing = Standing::weak;
    Origin origin = Origin::unknown;   // of the support the Standing rests on
    size_t support = 0;                // its index
    int sources = 0;                   // independent internal sources
    // Why, as stable codes: implausible, user_stated, own_message, directory, one_source, sources_agree,
    // outside, skowork, unknown_origin, unchecked, old, tentative, ended, disputed.
    std::vector<std::string> reasons;
};

// The Standing of a claim from its supports. `disputed_by`: the Standing of the other side of an unresolved
// disagreement.
Assessment assess(const std::vector<Support>& supports, long long now_ms, std::optional<Standing> disputed_by = std::nullopt);
// The Standing of a passage as such: its origin, lowered by what is known of its claims. Implausible claims do not lower
// a passage; they are listed next to it.
Assessment assess_passage(Origin origin, const std::vector<Validity>& claims, long long at_ms, long long now_ms);
// The ranking factor of a result (D7): strong 1.1, usable 1.0, weak 0.85, set aside 0.5.
double standing_factor(Standing s);

}  // namespace wb::knowledge
