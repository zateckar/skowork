// OIDC discovery parsing (client/identity Identity Provider Configuration); no network.
#include "identity/oidc.h"

#include <gtest/gtest.h>

using namespace wb;

namespace {

const std::string kIssuer = "https://login.example.com/realms/skowork";

json discovery() {
    return {{"issuer", kIssuer},
            {"authorization_endpoint", kIssuer + "/protocol/openid-connect/auth"},
            {"token_endpoint", kIssuer + "/protocol/openid-connect/token"},
            {"revocation_endpoint", kIssuer + "/protocol/openid-connect/revoke"},
            {"end_session_endpoint", kIssuer + "/protocol/openid-connect/logout"},
            {"userinfo_endpoint", kIssuer + "/protocol/openid-connect/userinfo"},
            {"jwks_uri", kIssuer + "/protocol/openid-connect/certs"}};
}

}  // namespace

TEST(OidcDiscovery, ReadsTheEndpoints) {
    const auto e = OidcProvider::parse_discovery(discovery(), kIssuer);
    ASSERT_TRUE(e) << e.error().message;
    EXPECT_EQ(e->issuer, kIssuer);
    EXPECT_EQ(e->authorization, kIssuer + "/protocol/openid-connect/auth");
    EXPECT_EQ(e->token, kIssuer + "/protocol/openid-connect/token");
    EXPECT_EQ(e->revocation, kIssuer + "/protocol/openid-connect/revoke");
    EXPECT_EQ(e->end_session, kIssuer + "/protocol/openid-connect/logout");
    EXPECT_EQ(e->userinfo, kIssuer + "/protocol/openid-connect/userinfo");
    EXPECT_EQ(e->jwks, kIssuer + "/protocol/openid-connect/certs");
}

TEST(OidcDiscovery, TheIssuerMustMatchExactly) {
    for (const std::string& other : {kIssuer + "/", std::string("https://login.example.com/realms/other"), std::string()}) {
        json doc = discovery();
        doc["issuer"] = other;
        const auto e = OidcProvider::parse_discovery(doc, kIssuer);
        ASSERT_FALSE(e) << other;
        EXPECT_EQ(e.error().code, "discovery");
    }
}

TEST(OidcDiscovery, RequiredEndpointsMustBePresentAndSecure) {
    for (const char* field : {"authorization_endpoint", "token_endpoint", "jwks_uri"}) {
        json missing = discovery();
        missing.erase(field);
        EXPECT_FALSE(OidcProvider::parse_discovery(missing, kIssuer)) << field;
        json plain = discovery();
        plain[field] = "http://login.example.com/x";
        EXPECT_FALSE(OidcProvider::parse_discovery(plain, kIssuer)) << field;
    }
}

TEST(OidcDiscovery, OptionalEndpointsMayBeAbsentButNotInsecure) {
    json doc = discovery();
    for (const char* field : {"revocation_endpoint", "end_session_endpoint", "userinfo_endpoint"}) doc.erase(field);
    const auto e = OidcProvider::parse_discovery(doc, kIssuer);
    ASSERT_TRUE(e);
    EXPECT_TRUE(e->revocation.empty());
    EXPECT_TRUE(e->end_session.empty());
    EXPECT_TRUE(e->userinfo.empty());
    for (const char* field : {"revocation_endpoint", "end_session_endpoint", "userinfo_endpoint"}) {
        json plain = discovery();
        plain[field] = "http://login.example.com/x";
        EXPECT_FALSE(OidcProvider::parse_discovery(plain, kIssuer)) << field;
    }
}
