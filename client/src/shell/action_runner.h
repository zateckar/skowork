// A view's user actions as host calls, one at a time: while one runs the view is busy (its buttons are disabled), and
// a failure is announced and handed to the view, which shows it where the action is.
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "base/json.h"

namespace wb::shell {

class Shell;

class ActionRunner {
public:
    // `rebuild` shows the new state; `set_error` keeps the failure of action `id`, or drops it (nullopt) when the action
    // starts again.
    using SetError = std::function<void(const std::string& id, std::optional<std::u16string> error)>;
    ActionRunner(Shell& shell, std::function<void()> rebuild, SetError set_error)
        : shell_(shell), rebuild_(std::move(rebuild)), set_error_(std::move(set_error)) {}
    ActionRunner(const ActionRunner&) = delete;
    ActionRunner& operator=(const ActionRunner&) = delete;

    bool busy() const { return running_.has_value(); }

    // Calls `method` unless an action is running. `done` gets the result; `current`, when given, is asked first and a
    // false drops the result (the view moved on meanwhile). `done` may close the view.
    void run(const std::string& id, const std::string& method, const json& params,
             std::function<void(const json&)> done = {}, std::function<bool()> current = {});

private:
    Shell& shell_;
    std::function<void()> rebuild_;
    SetError set_error_;
    std::optional<std::string> running_;
    std::shared_ptr<int> alive_ = std::make_shared<int>(0);
};

}  // namespace wb::shell
