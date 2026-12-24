// The host's module list (restructure-client-composition D3): every module comes after the ones it needs, and the
// methods registered before the modules start answer that their capability is not running.
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "support/inbox_harness.h"

#include <gtest/gtest.h>

#include <set>

namespace wb {
namespace {

struct Host {
    ThreadPool requests{1};
    ThreadPool work{1};
    ModuleContext context{LaunchArgs{}, requests, work};
    ModuleHost modules;
    Host() {
        context.quit = [](bool) {};
        context.status = [] { return json::object(); };
        add_modules(modules, context);
    }
};

TEST(Modules, EveryModuleIsListedAfterTheOnesItNeeds) {
    Host host;
    EXPECT_EQ(host.modules.order_problem(), "");
    std::set<std::string> names;
    for (const auto& m : host.modules.states()) EXPECT_TRUE(names.insert(m.name).second) << m.name << " is listed twice";
    EXPECT_EQ(names.size(), 30u);
}

TEST(Modules, AMethodOfACapabilityThatIsNotRunningAnswersUnavailable) {
    Host host;
    host.modules.register_rpc_all();
    for (const auto method : {contract::methods::policy_refresh, contract::methods::skills_sync, contract::methods::daily_report_status,
                              contract::methods::agenda_draft, contract::methods::telemetry_view}) {
        const auto handler = host.context.rpc.find(method, /*from_pipe=*/false);
        ASSERT_TRUE(handler) << method.str();
        const auto reply = (*handler)(json::object());
        ASSERT_FALSE(reply) << method.str();
        EXPECT_EQ(reply.error().code, "unavailable") << method.str();
    }
}

// Work queued before quitting still finds what publish() published while the pools drain; what publish_until_stop()
// published is gone, so its queued work is skipped.
TEST(Modules, AServiceIsWithdrawnAtStopOrAtRelease) {
    class Two final : public HostModule {
    public:
        Two(ModuleContext& host, ServiceSlot<int>& kept, ServiceSlot<int>& live) : HostModule(host, "two"), kept_(kept), live_(live) {}
        Status start() override {
            publish(kept_, std::make_shared<int>(1));
            publish_until_stop(live_, std::make_shared<int>(2));
            on<events::StatusChanged>([this](const events::StatusChanged&) { ++until_stop; });
            on_until_release<events::StatusChanged>([this](const events::StatusChanged&) { ++until_release; });
            return {};
        }
        int until_stop = 0, until_release = 0;
        ServiceSlot<int>& kept_;
        ServiceSlot<int>& live_;
    };
    Host host;
    ServiceSlot<int> kept, live;
    Two module(host.context, kept, live);
    ASSERT_TRUE(module.start());
    EXPECT_TRUE(kept);
    EXPECT_TRUE(live);
    module.stop();
    EXPECT_TRUE(kept);
    EXPECT_FALSE(live);
    host.context.bus.publish(events::StatusChanged{});
    module.release();
    EXPECT_FALSE(kept);
    host.context.bus.publish(events::StatusChanged{});
    EXPECT_EQ(module.until_stop, 0);
    EXPECT_EQ(module.until_release, 1);
}

// The Calendar page and the Agenda open Threads whose origin app.db does not store: the Thread opens all the same.
TEST(Modules, AThreadOpensAlsoWhenItsOriginIsNotStored) {
    Inbox inbox;
    for (const char* origin : {"calendar", "agenda", "meeting"}) {
        const auto t = new_thread(*inbox.env.rt, *inbox.svc, "Prepare", origin, json{{"title", "Prepare"}}, /*unread=*/false);
        ASSERT_TRUE(t) << origin << ": " << t.error().message;
        EXPECT_TRUE(inbox.env.rt->thread_exists(*t)) << origin;
    }
}

}  // namespace
}  // namespace wb
