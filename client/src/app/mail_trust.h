// What the client itself knows about the trust of mail (add-knowledge-trust): the origin fields of mail, calendar and
// Teams results, the evidence for Mail Check, the conditions for a send without the user, and the approval that
// knowledge.remember needs in a Thread that read outside content. Everything here can only make a decision stricter.
#pragma once

#include "mail/grounding.h"
#include "mail/mail_store.h"
#include "model/types.h"
#include "runtime/hooks.h"
#include "runtime/run_store.h"

#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace wb {

struct MailTrustEnv {
    std::function<runtime::RunStore*()> runs;      // null until the agent runs
    std::function<mail::MailStore*()> mail;        // null while mail is not available
    std::function<std::string()> account;          // the user's own mail address
    std::function<std::vector<std::string>()> addresses;  // all of the user's own addresses; optional
    std::function<std::vector<std::string>()> internal_domains;  // policy.knowledge.internal_domains
    std::function<bool()> origins_current;         // the origins of older knowledge are corrected (design D13)
    std::function<bool()> routine_replies;         // the user's setting "Send routine replies without asking me"
    std::function<model::IChatModel*()> model;     // for the review
    std::function<long long()> now;
    std::function<int(long long)> tz_offset_min;
};

// A mail Skowork sent without the user's approval (client/daily-report Mail Sent Without Approval).
struct UnapprovedMail {
    std::string thread_id, subject;
    std::vector<std::string> to;
    long long at_ms = 0;
    std::string run_id, call_id;
};

class MailTrust {
public:
    explicit MailTrust(MailTrustEnv env) : env_(std::move(env)) {}

    // Tool result fields {origin, standing} for a message, an event and a Teams sender.
    json message_origin(const mail::StoredMessage& message, const std::string& folder);
    json event_origin(const mail::StoredEvent& event);
    json sender_origin(const std::string& name, const std::string& address, bool mine);
    // The same as one phrase for a prompt: "a colleague", "outside the organization", "the user", "unknown".
    std::string author_phrase(const std::string& address);
    bool internal(const std::string& address);

    // Evidence For The Mail Check: the user's words and the Tool results of the Thread, and the answered mail.
    std::vector<mail::grounding::Evidence> evidence(const std::string& thread_id, const std::string& reply_to);
    mail::grounding::CheckResult check(const std::vector<mail::grounding::Evidence>& evidence, const json& args, bool unattended);
    // {findings, sources, compared} for the Approval card and the Agenda form.
    json check_json(const std::string& thread_id, const json& args, bool unattended);

    // mail.send's precheck: correctable findings, once per Run (Findings Before Approval).
    std::optional<std::string> correct(const std::string& run_id, const json& args);
    // mail.send's approval_preview: {"mail_check": {...}}.
    json preview(const std::string& run_id, const json& args);

    // The hook's decision for a call the handlers before it allow. Returns allow or require_approval, nothing else.
    runtime::ToolDecision decide(const runtime::ToolCallInfo& call);

    std::vector<UnapprovedMail> sent_without_approval(long long from_ms, long long to_ms);

    static constexpr int kDailyUnapproved = 20;

private:
    // Why this mail must wait for the user: a code for the card, or empty.
    std::string hold(const runtime::ToolCallInfo& call);
    std::string review(const mail::grounding::Draft& draft, const std::optional<mail::StoredMessage>& answered,
                       const std::vector<mail::grounding::Evidence>& evidence, const std::vector<size_t>& used);
    bool mine(const std::string& address);  // one of the user's own addresses
    bool thread_read_untrusted(const std::string& thread_id);

    MailTrustEnv env_;
    std::mutex mx_;
    std::map<std::string, std::string> holds_;     // Run id -> why its last mail waits
    struct Claim {
        std::string conversation, run_id, call_id;
        long long at = 0;
    };
    std::vector<Claim> claims_;  // allowed here and perhaps not yet in the ledger
};

// The BeforeToolCall handler for MailTrust::decide; registered after the policy handler.
class MailTrustHook final : public runtime::Hook {
public:
    explicit MailTrustHook(MailTrust& trust) : trust_(trust) {}
    runtime::ToolDecision before_tool_call(const runtime::ToolCallInfo& call) override { return trust_.decide(call); }

private:
    MailTrust& trust_;
};

}  // namespace wb
