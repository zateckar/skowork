// platform/win.h helpers: strict UTF-16 to UTF-8 conversion and job objects.
#include "platform/win.h"

#include <gtest/gtest.h>

using namespace wb;

TEST(PlatformWin, NarrowStrictRefusesUnpairedSurrogates) {
    EXPECT_EQ(narrow_strict(L""), std::string());
    EXPECT_EQ(narrow_strict(L"abc"), "abc");
    const wchar_t pair[] = {0xD83D, 0xDE00, 0};  // U+1F600
    EXPECT_EQ(narrow_strict(pair), "\xF0\x9F\x98\x80");
    const wchar_t lone_high[] = {L'a', 0xD83D, L'b', 0};
    const wchar_t lone_low[] = {0xDE00, 0};
    const wchar_t reversed[] = {0xDE00, 0xD83D, 0};
    EXPECT_EQ(narrow_strict(lone_high), std::nullopt);
    EXPECT_EQ(narrow_strict(lone_low), std::nullopt);
    EXPECT_EQ(narrow_strict(reversed), std::nullopt);
    EXPECT_EQ(narrow(lone_low), "\xEF\xBF\xBD");  // the lenient form substitutes U+FFFD
}

TEST(PlatformWin, MakeJobAppliesItsLimits) {
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
    li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    li.ProcessMemoryLimit = 64u << 20;
    auto job = make_job(li);
    ASSERT_TRUE(job) << job.error().message;
    ASSERT_TRUE(*job);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION read{};
    ASSERT_TRUE(::QueryInformationJobObject(job->get(), JobObjectExtendedLimitInformation, &read, sizeof read, nullptr));
    EXPECT_EQ(read.BasicLimitInformation.LimitFlags & (JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_PROCESS_MEMORY),
              static_cast<DWORD>(JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_PROCESS_MEMORY));
    EXPECT_EQ(read.ProcessMemoryLimit, static_cast<SIZE_T>(64u << 20));
}

TEST(PlatformWin, MakeJobFailsWithJobCodeForInvalidLimits) {
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
    li.BasicLimitInformation.LimitFlags = 0xFFFFFFFF;  // undefined flags are refused by SetInformationJobObject
    auto job = make_job(li);
    ASSERT_FALSE(job);
    EXPECT_EQ(job.error().code, "job");
}
