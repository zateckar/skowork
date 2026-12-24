// The host's module lifecycle (restructure-client-composition D3): start in order, a failed or unmet start reported and
// skipped, ready after every start, ticks only for started modules, stop and release in reverse order, release after stop.
#include "app/module.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

using namespace wb;

namespace {

using Calls = std::vector<std::string>;

class FakeModule final : public CapabilityModule {
public:
    FakeModule(std::string name, Calls& calls, std::vector<std::string_view> needs = {}, bool fail = false)
        : name_(std::move(name)), calls_(calls), needs_(std::move(needs)), fail_(fail) {}
    std::string_view name() const override { return name_; }
    std::vector<std::string_view> needs() const override { return needs_; }
    void register_rpc() override { calls_.push_back("rpc " + name_); }
    Status start() override {
        calls_.push_back("start " + name_);
        if (fail_) return make_error("unavailable", "no database");
        return {};
    }
    void ready() override { calls_.push_back("ready " + name_); }
    void tick(unsigned t) override { calls_.push_back("tick " + name_ + " " + std::to_string(t)); }
    void begin_stop() override { calls_.push_back("begin_stop " + name_); }
    void stop() override { calls_.push_back("stop " + name_); }
    void release() override { calls_.push_back("release " + name_); }
    void add_status(json& status) const override { status[name_] = true; }

private:
    std::string name_;
    Calls& calls_;
    std::vector<std::string_view> needs_;
    bool fail_;
};

}  // namespace

TEST(ModuleHost, LifecycleOrder) {
    Calls calls;
    ModuleHost host;
    host.add(std::make_unique<FakeModule>("storage", calls));
    host.add(std::make_unique<FakeModule>("mail", calls, std::vector<std::string_view>{"storage"}));
    host.register_rpc_all();
    host.start_all();
    host.ready_all();
    host.tick_all(1);
    host.begin_stop_all();
    host.stop_all();
    host.release_all();
    EXPECT_EQ(calls, (Calls{"rpc storage", "rpc mail", "start storage", "start mail", "ready storage", "ready mail",
                            "tick storage 1", "tick mail 1", "begin_stop storage", "begin_stop mail", "stop mail", "stop storage",
                            "release mail", "release storage"}));
}

// The failed module may have subscribed and queued work before it failed: it is stopped at once and released at the end.
TEST(ModuleHost, AFailedStartIsStoppedReportedAndReleased) {
    Calls calls, logged;
    ModuleHost host([&](const std::string& line) { logged.push_back(line); });
    host.add(std::make_unique<FakeModule>("storage", calls));
    host.add(std::make_unique<FakeModule>("mail", calls, std::vector<std::string_view>{}, /*fail=*/true));
    host.add(std::make_unique<FakeModule>("knowledge", calls));
    host.start_all();
    host.ready_all();
    host.tick_all(1);
    host.stop_all();
    host.release_all();
    EXPECT_EQ(calls, (Calls{"start storage", "start mail", "stop mail", "start knowledge", "ready storage", "ready knowledge",
                            "tick storage 1", "tick knowledge 1", "stop knowledge", "stop storage", "release knowledge",
                            "release mail", "release storage"}));
    EXPECT_EQ(logged, (Calls{"mail did not start: no database"}));
}

TEST(ModuleHost, AModuleWhoseNeedIsNotRunningIsNotStarted) {
    Calls calls;
    ModuleHost host;
    host.add(std::make_unique<FakeModule>("agent", calls, std::vector<std::string_view>{}, true));
    host.add(std::make_unique<FakeModule>("inbox", calls, std::vector<std::string_view>{"agent"}));
    host.add(std::make_unique<FakeModule>("mail", calls, std::vector<std::string_view>{"inbox"}));
    host.start_all();
    host.stop_all();
    host.release_all();
    EXPECT_EQ(calls, (Calls{"start agent", "stop agent", "release agent"}));
    const auto states = host.states();
    EXPECT_EQ(states[0].reason, "no database");
    EXPECT_EQ(states[1].reason, "it needs agent, which is not running");
    EXPECT_EQ(states[2].reason, "it needs inbox, which is not running");
    EXPECT_FALSE(states[2].started);
}

TEST(ModuleHost, TheListMustNameAModuleAfterTheOnesItNeeds) {
    Calls calls;
    ModuleHost right, wrong;
    right.add(std::make_unique<FakeModule>("a", calls));
    right.add(std::make_unique<FakeModule>("b", calls, std::vector<std::string_view>{"a"}));
    EXPECT_EQ(right.order_problem(), "");
    wrong.add(std::make_unique<FakeModule>("b", calls, std::vector<std::string_view>{"a"}));
    wrong.add(std::make_unique<FakeModule>("a", calls));
    EXPECT_EQ(wrong.order_problem(), "b needs a, which is not listed before it");
}

// app.status also describes what is not running.
TEST(ModuleHost, EveryModuleAddsItsStatus) {
    Calls calls;
    ModuleHost host;
    host.add(std::make_unique<FakeModule>("a", calls));
    host.add(std::make_unique<FakeModule>("b", calls, std::vector<std::string_view>{}, true));
    host.start_all();
    json status = json::object();
    host.add_status_all(status);
    EXPECT_EQ(status, (json{{"a", true}, {"b", true}}));
}

TEST(ModuleHost, SlowStepsAreTimedByModuleName) {
    Calls calls;
    ModuleHost host;
    host.add(std::make_unique<FakeModule>("teams", calls));
    host.start_all();
    long long now = 0;
    std::vector<std::pair<std::string, long long>> steps;
    host.stop_all([&](const std::string& step, long long ms) { steps.emplace_back(step, ms); }, [&] { return now += 1500; });
    ASSERT_EQ(steps.size(), 1u);
    EXPECT_EQ(steps[0].first, "teams");
    EXPECT_EQ(steps[0].second, 1500);
}
