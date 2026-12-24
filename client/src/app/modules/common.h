// What several modules share when they wire their services (restructure-client-composition D3).
#pragma once

#include "agenda/service.h"
#include "app/module_context.h"
#include "model/model_client.h"
#include "runtime/types.h"
#include "tools/extractor.h"

#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace wb {

namespace runtime { class AgentRuntime; }

inline constexpr char kAppLog[] = "app";

// The document text extractor of the tool sandbox, shared by the file tools, the Inbox, mail, knowledge and Remote tasks.
class DocumentExtractor {
public:
    explicit DocumentExtractor(tools::Extractor extractor) : extract(std::move(extractor)) {}
    const tools::Extractor extract;
};

// The MCP tools offered now, for the Local apps' MCP bridge (client/local-apps MCP Bridge).
class McpToolDefs {
public:
    void put(const runtime::ToolDef& def) {
        const std::lock_guard lock(mx_);
        defs_[def.id] = def;
    }
    void remove(const std::string& id) {
        const std::lock_guard lock(mx_);
        defs_.erase(id);
    }
    [[nodiscard]] std::optional<runtime::ToolDef> find(const std::string& id) const {
        const std::lock_guard lock(mx_);
        const auto it = defs_.find(id);
        return it == defs_.end() ? std::nullopt : std::optional<runtime::ToolDef>(it->second);
    }

private:
    mutable std::mutex mx_;
    std::map<std::string, runtime::ToolDef> defs_;
};

// Creates a Thread with its origin and announces it to the Inbox. An origin the store does not take is logged and left
// out; only for "system" Threads, which are found again by their origin, it is an error.
Result<std::string> new_thread(runtime::AgentRuntime& runtime, inbox::InboxService& inbox, const std::string& title,
                               const std::string& origin, const json& ref, bool unread);

// Adds a capability's tools to the agent runtime; one that is refused is logged as "<what>: <reason>".
void add_tools(ModuleContext& host, std::vector<runtime::ToolDef> tools, const std::string& what);

// Crash Reports (client/telemetry): the dump folder while crash reports are enabled, and the import of a written dump.
std::optional<std::filesystem::path> crash_dir(const ModuleContext& host);
void on_crash(const ModuleContext& host, const std::filesystem::path& dump, const std::string& process);

// The local offset from UTC in minutes at a moment (daylight saving included).
int local_offset_at(long long ms);

// Who the user is in mail, calendar and Chats: their addresses, and the name read from the address.
agenda::Identity user_identity(const ModuleContext& host);

// The Windows display name ("Novák Jan" in many directories) in both orders (client/skills Save Thread As Skill).
std::vector<std::string> user_display_names();

// The speech package folder the stt worker loads from; empty when no complete package is active. The only location the
// client reads speech files from.
std::filesystem::path active_speech_path(const std::filesystem::path& data_root);
// Runs stt.transcribe in the stt worker with the active speech package.
Result<json> transcribe(const ModuleContext& host, json params);

// One question to a model role outside a Run.
Result<std::string> ask_model(const ModuleContext& host, model::ChatRequest request);

// Opens a file, folder or address with the shell; `verb` "open" or "explore".
Status open_in_shell(const std::string& target, const wchar_t* verb);

// Host methods run on the main thread and answered to the calling thread within 10 seconds (development hooks).
Result<json> on_main_thread(std::function<json()> fn, const std::string& what);

}  // namespace wb
