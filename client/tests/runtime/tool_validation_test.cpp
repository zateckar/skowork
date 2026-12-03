// Every built-in tool family's definitions pass the registration check (AgentRuntime::add_tool -> runtime::validate),
// so a tightened check cannot silently drop a production tool. The definitions are only built, never called.
#include "app/skill_save_tool.h"
#include "apps/apps.h"
#include "browser/service.h"
#include "computer/service.h"
#include "runtime/tools.h"
#include "scheduler/task_tools.h"
#include "tools/files.h"
#include "tools/image.h"
#include "tools/shell.h"
#include "tools/web.h"

#include <gtest/gtest.h>

using namespace wb;

namespace {

void expect_valid(const std::vector<runtime::ToolDef>& tools, const char* family) {
    EXPECT_FALSE(tools.empty()) << family;
    for (const auto& t : tools) {
        const Status s = runtime::validate(t);
        EXPECT_TRUE(s) << family << ": " << (s ? std::string{} : s.error().message);
    }
}

}  // namespace

TEST(RuntimeToolValidation, EveryBuiltInFamilyRegisters) {
    expect_valid(tools::file_tools({}), "files");
    expect_valid({tools::shell_tool({})}, "shell");
    expect_valid({tools::web_fetch_tool({})}, "web");
    expect_valid({tools::image_generate_tool({})}, "image");
    expect_valid(scheduler::task_tools([] { return static_cast<scheduler::Scheduler*>(nullptr); }), "tasks");
    expect_valid(apps::app_tools({}), "apps");
    expect_valid(browser::browser_tools(nullptr), "browser");
    expect_valid(computer::computer_tools(nullptr), "computer");
    expect_valid({skill_save_tool([] { return skills::AgentSkillEnv{}; })}, "skills.save");
}
