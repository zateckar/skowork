// The host's module lifecycle (restructure-client-composition D3): start in order, a failed start reported and skipped,
// ticks only for started modules, stop and release in reverse order, release after stop.
#include "app/event_bus.h"
#include "app/module.h"
#include "app/services.h"
#include "host/rpc.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

using namespace wb;

namespace {

struct Recorder {
    std::vector<std::string> calls;
};

class FakeModule final : public CapabilityModule {
public:
    FakeModule(std::string name, Recorder& rec, bool fail = false) : name_(std::move(name)), rec_(rec), fail_(fail) {}
    std::string_view name() const override { return name_; }
    Status start(ModuleContext&) override {
        rec_.calls.push_back("start " + name_);
        if (fail_) return make_error("unavailable", name_ + " needs the agent");
        return {};
    }
    void tick(unsigned t) override { rec_.calls.push_back("tick " + name_ + " " + std::to_string(t)); }
    void stop() override { rec_.calls.push_back("stop " + name_); }
    void release() override { rec_.calls.push_back("release " + name_); }

private:
    std::string name_;
    Recorder& rec_;
    bool fail_;
};

struct Context {
    RpcRegistry rpc;
    EventBus bus;
    Services services;
    ModuleContext ctx{rpc, bus, services, [](std::function<void()> f) { f(); }, [](std::function<void()> f) { f(); }};
};

}  // namespace

TEST(ModuleHost, LifecycleOrderAndAFailedStart) {
    Recorder rec;
    std::vector<std::string> logged;
    ModuleHost host([&](const std::string& line) { logged.push_back(line); });
    host.add(std::make_unique<FakeModule>("storage", rec));
    host.add(std::make_unique<FakeModule>("mail", rec, /*fail=*/true));
    host.add(std::make_unique<FakeModule>("knowledge", rec));
    Context c;
    host.start_all(c.ctx);
    host.tick_all(1);
    host.stop_all();
    host.release_all();
    EXPECT_EQ(rec.calls, (std::vector<std::string>{"start storage", "start mail", "start knowledge", "tick storage 1",
                                                   "tick knowledge 1", "stop knowledge", "stop storage",
                                                   "release knowledge", "release storage"}));
    ASSERT_EQ(logged.size(), 1u);
    EXPECT_EQ(logged[0], "mail did not start: mail needs the agent");
}

TEST(ModuleHost, StatesReportWhyAModuleIsNotRunning) {
    Recorder rec;
    ModuleHost host;
    host.add(std::make_unique<FakeModule>("a", rec));
    host.add(std::make_unique<FakeModule>("b", rec, true));
    Context c;
    host.start_all(c.ctx);
    const auto states = host.states();
    ASSERT_EQ(states.size(), 2u);
    EXPECT_TRUE(states[0].started);
    EXPECT_FALSE(states[1].started);
    EXPECT_EQ(states[1].reason, "b needs the agent");
    host.stop_all();
    host.release_all();
    EXPECT_FALSE(host.states()[0].started);
}

TEST(ModuleHost, SlowStepsAreTimedByModuleName) {
    Recorder rec;
    ModuleHost host;
    host.add(std::make_unique<FakeModule>("teams", rec));
    Context c;
    host.start_all(c.ctx);
    long long now = 0;
    std::vector<std::pair<std::string, long long>> steps;
    host.stop_all([&](const std::string& step, long long ms) { steps.emplace_back(step, ms); },
                  [&] { return now += 1500; });
    ASSERT_EQ(steps.size(), 1u);
    EXPECT_EQ(steps[0].first, "teams");
    EXPECT_EQ(steps[0].second, 1500);
}
