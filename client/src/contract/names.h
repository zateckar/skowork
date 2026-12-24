// The names the host and the window share (restructure-client-composition D1). This file is the one place a name is
// written: host registration, window calls, window events and control-channel pushes use these constants, so a wrong
// name does not compile. Keep each list sorted; tests check uniqueness and the naming pattern.
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace wb::contract {

namespace detail {
struct Factory;
}  // namespace detail

// A name of one kind. Only this library creates values, so code elsewhere cannot spell a name of its own.
template <class Kind>
class Name {
public:
    [[nodiscard]] constexpr std::string_view str() const { return name_; }
    [[nodiscard]] std::string string() const { return std::string(name_); }
    friend constexpr bool operator==(Name a, Name b) { return a.name_ == b.name_; }
    friend constexpr bool operator<(Name a, Name b) { return a.name_ < b.name_; }

private:
    friend struct detail::Factory;
    constexpr explicit Name(std::string_view name) : name_(name) {}
    std::string_view name_;
};

struct MethodKind {};
struct WindowEventKind {};
struct PushTypeKind {};
using Method = Name<MethodKind>;            // a host method, called by the window or on the local API
using WindowEvent = Name<WindowEventKind>;  // an event the host sends to the window
using PushType = Name<PushTypeKind>;        // a control-channel push type

namespace detail {
struct Factory {
    template <class Kind>
    static constexpr Name<Kind> make(std::string_view name) { return Name<Kind>(name); }
};
}  // namespace detail

// The constant of a list whose wire name is `name`, for a name read from the outside (a push envelope).
template <class Kind, std::size_t N>
constexpr std::optional<Name<Kind>> find(const std::array<Name<Kind>, N>& all, std::string_view name) {
    for (const Name<Kind>& n : all)
        if (n.str() == name) return n;
    return std::nullopt;
}

}  // namespace wb::contract
