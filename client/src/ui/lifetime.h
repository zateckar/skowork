// An element's lifetime for the callbacks it hands out (host replies, timers): a callback made with guard() does
// nothing once the element is gone. It converts to the weak token the older code captures by hand.
#pragma once

#include <memory>
#include <utility>

namespace wb::ui {

class Lifetime {
public:
    Lifetime() = default;
    Lifetime(const Lifetime&) = delete;
    Lifetime& operator=(const Lifetime&) = delete;

    // `fn`, run only while the owner lives.
    template <class F>
    auto guard(F fn) const {
        return [alive = std::weak_ptr<int>(alive_), fn = std::move(fn)](auto&&... args) mutable {
            if (alive.lock()) fn(std::forward<decltype(args)>(args)...);
        };
    }
    operator std::weak_ptr<int>() const { return alive_; }

private:
    std::shared_ptr<int> alive_ = std::make_shared<int>(0);
};

}  // namespace wb::ui
