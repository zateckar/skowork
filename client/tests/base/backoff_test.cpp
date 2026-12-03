#include "base/backoff.h"

#include <gtest/gtest.h>

#include <algorithm>

using namespace wb;

TEST(Backoff, GrowsWithJitterAndCaps) {
    Backoff b(std::chrono::milliseconds(1000), std::chrono::milliseconds(8000), 42);
    std::chrono::milliseconds prev_cap(0);
    for (int i = 0; i < 10; ++i) {
        const auto d = b.next();
        const auto cap = std::min(std::chrono::milliseconds(1000 << std::min(i, 3)), std::chrono::milliseconds(8000));
        EXPECT_GE(d, cap / 2);
        EXPECT_LE(d, cap);
        prev_cap = cap;
    }
    b.reset();
    EXPECT_LE(b.next(), std::chrono::milliseconds(1000));
}
