// The seams of model access: the HTTP transport and the token source. Production uses WinHTTP and the identity
// token manager; tests inject a scripted gateway.
#pragma once

#include "base/result.h"
#include "platform/http.h"

#include <string>

namespace wb {
class TokenManager;  // identity/token_manager.h
}  // namespace wb

namespace wb::model {

class ITransport {
public:
    virtual ~ITransport() = default;
    virtual Result<HttpResponse> send(const HttpRequest& request) = 0;
};

class WinHttpTransport final : public ITransport {
public:
    Result<HttpResponse> send(const HttpRequest& request) override { return http().send(request); }
};

// Access tokens for the gateway (client/identity: refreshed when fewer than 60 s remain, one refresh-and-retry on 401).
class IGatewayAuth {
public:
    virtual ~IGatewayAuth() = default;
    virtual Result<std::string> access_token() = 0;
    virtual Result<std::string> refresh_after_unauthorized(const std::string& rejected) = 0;
    virtual void session_rejected(const std::string& reason) = 0;
};

// Adapts a token source with these three operations (the identity TokenManager in production) to IGatewayAuth. It is
// a template so that model access does not depend on client/identity: it is instantiated where the token source is a
// complete type (the app includes identity/token_manager.h).
template <typename Tokens>
class TokenSourceAuth final : public IGatewayAuth {
public:
    explicit TokenSourceAuth(Tokens& tokens) : tokens_(tokens) {}
    Result<std::string> access_token() override { return tokens_.access_token(); }
    Result<std::string> refresh_after_unauthorized(const std::string& rejected) override {
        return tokens_.refresh_after_unauthorized(rejected);
    }
    void session_rejected(const std::string& reason) override { tokens_.session_rejected(reason); }

private:
    Tokens& tokens_;
};

using TokenManagerAuth = TokenSourceAuth<TokenManager>;

}  // namespace wb::model
