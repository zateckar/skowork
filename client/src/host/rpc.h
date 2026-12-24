// One method registry for the native window and the local API (named pipe, JSON-RPC 2.0).
// Every capability registers its methods here; handlers run on the thread pool and may block. A handler that throws
// returns the error "internal" instead of ending the host (improve-client-internals D1).
#pragma once

#include "base/json.h"
#include "base/result.h"
#include "contract/methods.h"

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wb {

// pipe: the local API only, never the window (add-evaluation-export design D1).
enum class RpcExposure { ui, ui_and_pipe, pipe };

// Methods that development builds also offer on the local API for end-to-end tests; release builds keep them in the
// window only.
#ifdef SKOWORK_DEV_ENDPOINTS
inline constexpr RpcExposure kUiAndDevPipe = RpcExposure::ui_and_pipe;
#else
inline constexpr RpcExposure kUiAndDevPipe = RpcExposure::ui;
#endif

class RpcRegistry {
public:
    using Handler = std::function<Result<json>(const json& params)>;

    // A second registration of the same method replaces the first and is logged as a warning.
    void add(contract::Method method, RpcExposure exposure, Handler handler);
    // Returns nullptr when unknown, not exposed on the pipe (from_pipe) or pipe-only (from the window). The handler
    // stays valid while the caller holds it, even if the method is registered again meanwhile.
    [[nodiscard]] std::shared_ptr<const Handler> find(contract::Method method, bool from_pipe) const { return find(method.str(), from_pipe); }
    // By the name a request carries (the local API).
    [[nodiscard]] std::shared_ptr<const Handler> find(std::string_view method, bool from_pipe) const;
    // The registered method names, sorted.
    [[nodiscard]] std::vector<std::string> names() const;

    // JSON-RPC 2.0 over the pipe: {"jsonrpc":"2.0","id":..,"method":..,"params":..}.
    std::string handle_pipe_request(const std::string& request) const;

private:
    struct Entry {
        RpcExposure exposure;
        std::shared_ptr<const Handler> handler;
    };
    mutable std::mutex mx_;
    std::map<std::string, Entry, std::less<>> methods_;
};

// The reply of a method whose work returns only a Status: an empty object on success.
inline Result<json> rpc_reply(const Status& status) {
    if (!status) return status.error();
    return json::object();
}

// Registers the methods of one service that may not be running (it starts late or is switched off by policy). A method
// called while `service` returns nullptr fails with "unavailable" and `unavailable_message`.
template <class Svc>
class ServiceMethods {
public:
    using Method = std::function<Result<json>(Svc&, const json& params)>;

    ServiceMethods(RpcRegistry& rpc, RpcExposure exposure, std::function<Svc*()> service, std::string unavailable_message)
        : rpc_(rpc), exposure_(exposure), service_(std::move(service)), unavailable_(std::move(unavailable_message)) {}

    void add(contract::Method method, Method fn) const {
        rpc_.add(method, exposure_, [service = service_, message = unavailable_, fn = std::move(fn)](const json& p) -> Result<json> {
            Svc* s = service ? service() : nullptr;
            if (!s) return make_error("unavailable", message);
            return fn(*s, p);
        });
    }
    // A method whose work returns only a Status.
    void add_status(contract::Method method, std::function<Status(Svc&, const json& params)> fn) const {
        add(method, [fn = std::move(fn)](Svc& s, const json& p) { return rpc_reply(fn(s, p)); });
    }

private:
    RpcRegistry& rpc_;
    RpcExposure exposure_;
    std::function<Svc*()> service_;
    std::string unavailable_;
};

}  // namespace wb
