// UTF-8 <-> UTF-16 for the UI (add-native-ui): DirectWrite indexes text in UTF-16 code units, so the portable UI
// core keeps text as std::u16string. Invalid UTF-8 becomes U+FFFD.
#pragma once

#include <string>
#include <string_view>

namespace wb::ui {

std::u16string to_utf16(std::string_view utf8);
std::string to_utf8(std::u16string_view utf16);
// Short for to_utf16, for the views' many conversions of host text.
inline std::u16string u16(std::string_view utf8) { return to_utf16(utf8); }

// The UI's whitespace in typed text: space, tab, CR and LF.
inline constexpr std::u16string_view kSpace16 = u" \t\r\n";
// `s` without leading and trailing whitespace (kSpace16).
inline std::u16string trim16(std::u16string_view s) {
    const size_t a = s.find_first_not_of(kSpace16);
    if (a == std::u16string_view::npos) return {};
    return std::u16string(s.substr(a, s.find_last_not_of(kSpace16) - a + 1));
}
// True when `s` is empty or only whitespace (kSpace16).
inline bool blank16(std::u16string_view s) { return s.find_first_not_of(kSpace16) == std::u16string_view::npos; }

}  // namespace wb::ui
