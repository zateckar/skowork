#include "base/encoding.h"

#include <gtest/gtest.h>

#include <cstring>

using namespace wb;

TEST(Encoding, Base64RoundTripAndRfc4648Vectors) {
    const std::pair<const char*, const char*> v[] = {{"", ""}, {"f", "Zg=="}, {"fo", "Zm8="}, {"foo", "Zm9v"},
                                                      {"foob", "Zm9vYg=="}, {"fooba", "Zm9vYmE="}, {"foobar", "Zm9vYmFy"}};
    for (const auto& [plain, enc] : v) {
        const bytes b(plain, plain + std::strlen(plain));
        EXPECT_EQ(base64_encode(b), enc);
        auto d = base64_decode(enc);
        ASSERT_TRUE(d);
        EXPECT_EQ(to_string(*d), plain);
    }
}

TEST(Encoding, Base64UrlHasNoPaddingAndUrlAlphabet) {
    const bytes b = {0xfb, 0xff, 0xfe};
    EXPECT_EQ(base64url_encode(b), "-__-");
    EXPECT_EQ(base64url_encode(std::string_view("f")), "Zg");
    auto d = base64url_decode("-__-");
    ASSERT_TRUE(d);
    EXPECT_EQ(*d, b);
    EXPECT_TRUE(base64url_decode("Zg"));
}

TEST(Encoding, RejectsInvalidInput) {
    EXPECT_FALSE(base64_decode("Zm9v!"));
    EXPECT_FALSE(base64url_decode("Zm+v"));
    EXPECT_FALSE(base64url_decode("Z"));
}

TEST(Encoding, Hex) {
    const bytes b = {0x00, 0xab, 0xff};
    EXPECT_EQ(hex_encode(b), "00abff");
    EXPECT_EQ(hex_encode(b, true), "00ABFF");
    EXPECT_EQ(hex_encode(std::string_view("A\n")), "410a");
    EXPECT_EQ(hex_encode(bytes{}), "");
    EXPECT_EQ(hex_byte(0x0f), "0f");
    EXPECT_EQ(hex_byte(0xe0, true), "E0");
    EXPECT_EQ(hex_u64(0x0123456789abcdefULL), "0123456789abcdef");
    EXPECT_EQ(hex_u64(0), "0000000000000000");
}

TEST(Encoding, HexDigitReadsEitherCaseAndRejectsTheRest) {
    EXPECT_EQ(hex_digit('0'), 0);
    EXPECT_EQ(hex_digit('9'), 9);
    EXPECT_EQ(hex_digit('a'), 10);
    EXPECT_EQ(hex_digit('F'), 15);
    for (const char c : {'g', 'G', '/', ':', '@', '`', ' ', '\0', static_cast<char>(0xC3)}) EXPECT_EQ(hex_digit(c), -1) << static_cast<int>(c);
    static_assert(hex_digit('b') == 11);
}
