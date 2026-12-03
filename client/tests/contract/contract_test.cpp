// The host-window contract (restructure-client-composition D1): every name is unique, sorted and well formed.
#include "contract/events.h"
#include "contract/methods.h"
#include "contract/push_types.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <regex>
#include <set>
#include <string>

using namespace wb::contract;

namespace {

template <class List>
void expect_unique_and_sorted(const List& all) {
    std::set<std::string> seen;
    for (const auto& n : all) EXPECT_TRUE(seen.insert(std::string(n.str())).second) << n.str();
    EXPECT_TRUE(std::is_sorted(all.begin(), all.end())) << "keep the list sorted";
}

template <class List>
void expect_pattern(const List& all, const std::regex& pattern) {
    for (const auto& n : all) EXPECT_TRUE(std::regex_match(std::string(n.str()), pattern)) << n.str();
}

}  // namespace

TEST(Contract, MethodNamesAreUniqueSortedAndAreaDotted) {
    expect_unique_and_sorted(methods::all);
    expect_pattern(methods::all, std::regex(R"([a-z][a-z_]*(\.[a-z][a-z_]*)+)"));
}

TEST(Contract, WindowEventNamesAreUniqueAndSorted) {
    expect_unique_and_sorted(events::all);
    expect_pattern(events::all, std::regex(R"([a-z][a-z_]*(\.[a-z][a-z_]*)*)"));
}

TEST(Contract, PushTypesAreUniqueSortedAndKebabCase) {
    expect_unique_and_sorted(push::all);
    expect_pattern(push::all, std::regex("[a-z]+(-[a-z]+)*"));
}

TEST(Contract, ConstantsCarryTheirWireNames) {
    EXPECT_EQ(methods::threads_list.str(), "threads.list");
    EXPECT_EQ(events::run_event.str(), "run.event");
    EXPECT_EQ(push::remote_task_claimed.str(), "remote-task-claimed");
    static_assert(methods::app_status == methods::app_status);
}
