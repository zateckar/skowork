// JSON for every client module: nlohmann/json (add-agent-runtime design D1a).
// Untrusted input is parsed with parse_json(), which never throws.
#pragma once

#include "base/strings.h"

#include <nlohmann/json.hpp>

#include <climits>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wb {

using json = nlohmann::json;

// Reads one policy key's value; nullopt when the key is not set (the policy engine owns the values).
using PolicyLookup = std::function<std::optional<json>(const std::string& key)>;

// Parses text; returns nullopt for malformed input (no exceptions for untrusted data).
inline std::optional<json> parse_json(std::string_view text) {
    json j = json::parse(text.begin(), text.end(), nullptr, /*allow_exceptions=*/false);
    if (j.is_discarded()) return std::nullopt;
    return j;
}

// Typed field accessors that tolerate missing keys and wrong types.
inline std::string jstr(const json& j, const char* key, std::string fallback = {}) {
    if (!j.is_object()) return fallback;
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : fallback;
}

// A JSON number as a long long (a fraction is cut); nullopt for any other value, or a number outside the range of long
// long, which has no conversion (the cast would be undefined).
inline std::optional<long long> json_int(const json& v) {
    if (v.is_number_unsigned()) {
        const auto u = v.get<unsigned long long>();
        return u <= static_cast<unsigned long long>(LLONG_MAX) ? std::optional<long long>(static_cast<long long>(u)) : std::nullopt;
    }
    if (v.is_number_integer()) return v.get<long long>();
    if (v.is_number_float()) {
        const double d = v.get<double>();
        if (d >= -9223372036854775808.0 && d < 9223372036854775808.0) return static_cast<long long>(d);
    }
    return std::nullopt;
}

inline long long jint(const json& j, const char* key, long long fallback = 0) {
    if (!j.is_object()) return fallback;
    const auto it = j.find(key);
    return it == j.end() ? fallback : json_int(*it).value_or(fallback);
}

inline bool jbool(const json& j, const char* key, bool fallback = false) {
    if (!j.is_object()) return fallback;
    const auto it = j.find(key);
    return it != j.end() && it->is_boolean() ? it->get<bool>() : fallback;
}

inline const json* jobj(const json& j, const char* key) {
    if (!j.is_object()) return nullptr;
    const auto it = j.find(key);
    return it != j.end() && (it->is_object() || it->is_array()) ? &*it : nullptr;
}

// A JSON number as a double; fallback for a missing key or any other value.
inline double jnum(const json& j, const char* key, double fallback = 0) {
    if (!j.is_object()) return fallback;
    const auto it = j.find(key);
    return it != j.end() && it->is_number() ? it->get<double>() : fallback;
}

// The array under key, or nullptr when it is missing or not an array.
inline const json* jarr(const json& j, const char* key) {
    if (!j.is_object()) return nullptr;
    const auto it = j.find(key);
    return it != j.end() && it->is_array() ? &*it : nullptr;
}

// The string elements of an array, in order; other elements are skipped, and anything but an array gives none.
inline std::vector<std::string> json_strings(const json& v) {
    std::vector<std::string> out;
    if (v.is_array())
        for (const auto& x : v)
            if (x.is_string()) out.push_back(x.get<std::string>());
    return out;
}

// The string elements of the array under key (see json_strings).
inline std::vector<std::string> jstrings(const json& j, const char* key) {
    const json* a = jarr(j, key);
    return a ? json_strings(*a) : std::vector<std::string>{};
}

// The string elements of an array, trimmed (wb::trim), in order; strings that trim to nothing are skipped too.
inline std::vector<std::string> json_strings_trimmed(const json& v) {
    std::vector<std::string> out;
    for (const auto& x : json_strings(v))
        if (auto t = trim(x); !t.empty()) out.push_back(std::move(t));
    return out;
}

// The trimmed, non-empty string elements of the array under key (see json_strings_trimmed).
inline std::vector<std::string> jstrings_trimmed(const json& j, const char* key) {
    const json* a = jarr(j, key);
    return a ? json_strings_trimmed(*a) : std::vector<std::string>{};
}

}  // namespace wb
