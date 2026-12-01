// A cited source's reference (client/work-inbox Opening Cited Sources): "mail:<id>", "calendar:<id>" and
// "teams:<conversation>[/<message>]" from the local Outlook and Teams copies, "skowork://thread/<id>", web addresses, or
// anything else (an indexed file's reference).
#pragma once

#include <string>
#include <string_view>

namespace wb {

struct SourceRef {
    enum class Kind { thread, web, mail, calendar, teams, other } kind = Kind::other;
    std::string id;            // the Thread, mail, event or Teams conversation
    std::string message;       // a Teams message within the conversation, when known
};

inline SourceRef parse_source_ref(std::string_view ref) {
    SourceRef r;
    const auto rest = [&](std::string_view prefix) { return std::string(ref.substr(prefix.size())); };
    if (ref.starts_with("skowork://thread/")) r = {SourceRef::Kind::thread, rest("skowork://thread/"), {}};
    else if (ref.starts_with("https://") || ref.starts_with("http://")) r = {SourceRef::Kind::web, std::string(ref), {}};
    else if (ref.starts_with("mail:")) r = {SourceRef::Kind::mail, rest("mail:"), {}};
    else if (ref.starts_with("calendar:")) r = {SourceRef::Kind::calendar, rest("calendar:"), {}};
    else if (ref.starts_with("teams:")) {
        std::string v = rest("teams:");
        const auto slash = v.find('/');
        r.kind = SourceRef::Kind::teams;
        r.id = v.substr(0, slash);
        if (slash != std::string::npos) r.message = v.substr(slash + 1);
    } else r.id = std::string(ref);
    if (r.kind != SourceRef::Kind::other && r.kind != SourceRef::Kind::web && r.id.empty()) r.kind = SourceRef::Kind::other;
    return r;
}

// The Teams deep link that opens a conversation, or the message in it (msteams: opens the installed Teams app).
inline std::string teams_deep_link(const SourceRef& r) {
    return r.message.empty() ? "msteams:/l/chat/" + r.id + "/0" : "msteams:/l/message/" + r.id + "/" + r.message;
}

}  // namespace wb
