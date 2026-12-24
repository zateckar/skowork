#include "host/rpc.h"

#include "platform/log.h"

#include <exception>

namespace wb {
namespace {

constexpr char kLog[] = "rpc";

}  // namespace

void RpcRegistry::add(contract::Method name, RpcExposure exposure, Handler handler) {
    const std::string method = name.string();
    // The guard keeps one failing handler from ending the host (improve-client-internals D1).
    auto guarded = std::make_shared<const Handler>([method, h = std::move(handler)](const json& params) -> Result<json> {
        try {
            return h(params);
        } catch (const std::exception& e) {
            log::error(kLog, method + " failed: " + e.what());
        } catch (...) {
            log::error(kLog, method + " failed with an unknown exception");
        }
        return make_error("internal", "The request failed. Details are in the diagnostic log.");
    });
    const std::lock_guard lock(mx_);
    if (methods_.contains(method)) log::warn(kLog, method + " is registered twice; the later handler is used");
    methods_[method] = Entry{exposure, std::move(guarded)};
}

std::shared_ptr<const RpcRegistry::Handler> RpcRegistry::find(std::string_view method, bool from_pipe) const {
    const std::lock_guard lock(mx_);
    const auto it = methods_.find(method);
    if (it == methods_.end()) return nullptr;
    if (from_pipe && it->second.exposure == RpcExposure::ui) return nullptr;
    if (!from_pipe && it->second.exposure == RpcExposure::pipe) return nullptr;
    return it->second.handler;
}

std::vector<std::string> RpcRegistry::names() const {
    const std::lock_guard lock(mx_);
    std::vector<std::string> out;
    out.reserve(methods_.size());
    for (const auto& [name, entry] : methods_) out.push_back(name);
    return out;
}

std::string RpcRegistry::handle_pipe_request(const std::string& request) const {
    auto req = parse_json(request);
    json id = nullptr;
    auto error = [&](int code, const std::string& message) {
        return json{{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", message}}}}.dump();
    };
    if (!req || !req->is_object()) return error(-32700, "parse error");
    if (const auto it = req->find("id"); it != req->end()) id = *it;
    const std::string method = jstr(*req, "method");
    if (method.empty()) return error(-32600, "invalid request");
    const auto h = find(method, true);
    if (!h) return error(-32601, "method not found");
    json params = json::object();
    if (const auto it = req->find("params"); it != req->end()) params = *it;
    auto result = (*h)(params);
    if (!result) return json{{"jsonrpc", "2.0"}, {"id", id},
                             {"error", {{"code", -32000}, {"message", result.error().message},
                                        {"data", {{"code", result.error().code}}}}}}.dump();
    return json{{"jsonrpc", "2.0"}, {"id", id}, {"result", *result}}.dump();
}

}  // namespace wb
