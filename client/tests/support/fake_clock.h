// A wb::Clock that stands still until a test moves it.
#pragma once

#include <chrono>

#include "base/time.h"

namespace wb::test {

class FakeClock final : public Clock {
public:
    [[nodiscard]] sys_clock::time_point now() const override { return t; }
    template <typename Rep, typename Period>
    void advance(std::chrono::duration<Rep, Period> d) {
        t += std::chrono::duration_cast<sys_clock::duration>(d);
    }
    [[nodiscard]] long long secs() const { return unix_seconds(); }

    sys_clock::time_point t = sys_clock::time_point(std::chrono::seconds(1'800'000'000));  // 2027-01-15
};

}  // namespace wb::test
