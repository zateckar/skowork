#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wb {

using bytes = std::vector<std::uint8_t>;

std::string base64_encode(const std::uint8_t* data, size_t n);
inline std::string base64_encode(const bytes& b) { return base64_encode(b.data(), b.size()); }
std::optional<bytes> base64_decode(std::string_view s);

// RFC 4648 section 5, without padding.
std::string base64url_encode(const std::uint8_t* data, size_t n);
inline std::string base64url_encode(const bytes& b) { return base64url_encode(b.data(), b.size()); }
inline std::string base64url_encode(std::string_view s) {
    return base64url_encode(reinterpret_cast<const std::uint8_t*>(s.data()), s.size());
}
std::optional<bytes> base64url_decode(std::string_view s);

// Two hex digits per byte, lower-case unless `upper`.
std::string hex_encode(const std::uint8_t* data, size_t n, bool upper = false);
inline std::string hex_encode(const bytes& b, bool upper = false) { return hex_encode(b.data(), b.size(), upper); }
inline std::string hex_encode(std::string_view s, bool upper = false) {
    return hex_encode(reinterpret_cast<const std::uint8_t*>(s.data()), s.size(), upper);
}
inline std::string hex_byte(std::uint8_t b, bool upper = false) { return hex_encode(&b, 1, upper); }
// The value of one hex digit (either case), or -1 for any other character.
constexpr int hex_digit(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
// The 16 hex digits of v, most significant first.
std::string hex_u64(std::uint64_t v);

inline std::string to_string(const bytes& b) { return std::string(b.begin(), b.end()); }

}  // namespace wb
