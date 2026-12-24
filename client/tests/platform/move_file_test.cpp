#include "platform/move_file.h"
#include "support/temp_dir.h"

#include <gtest/gtest.h>

#include <fstream>
#include <thread>

namespace wb {
namespace {

void write(const std::filesystem::path& p, const char* text) { std::ofstream(p, std::ios::binary) << text; }
std::string read(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
// Held as a scanner holds it: others may read and write, but not replace it.
unique_file hold(const std::filesystem::path& p) {
    return unique_file(::CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
}

TEST(FileMove, ReplacesAFileThatIsHeldForAMoment) {
    const test::TempDir t;
    write(t.path / "new", "new");
    write(t.path / "target", "old");
    unique_file held = hold(t.path / "target");
    ASSERT_TRUE(held);
    std::jthread release([&] {
        ::Sleep(200);
        held.reset();
    });
    EXPECT_TRUE(move_file(t.path / "new", t.path / "target", MOVEFILE_REPLACE_EXISTING)) << ::GetLastError();
    EXPECT_EQ(read(t.path / "target"), "new");
}

TEST(FileMove, AFileHeldForGoodFailsWithItsReasonAndKeepsBothFiles) {
    const test::TempDir t;
    write(t.path / "new", "new");
    write(t.path / "target", "old");
    const unique_file held = hold(t.path / "target");
    ASSERT_TRUE(held);
    EXPECT_FALSE(move_file(t.path / "new", t.path / "target", MOVEFILE_REPLACE_EXISTING));
    const DWORD e = ::GetLastError();
    EXPECT_TRUE(e == ERROR_ACCESS_DENIED || e == ERROR_SHARING_VIOLATION) << e;
    EXPECT_EQ(read(t.path / "new"), "new");
    EXPECT_EQ(read(t.path / "target"), "old");
}

TEST(FileMove, AMissingFileFailsAtOnce) {
    const test::TempDir t;
    const auto begin = ::GetTickCount64();
    EXPECT_FALSE(move_file(t.path / "none", t.path / "target", 0));
    EXPECT_EQ(::GetLastError(), static_cast<DWORD>(ERROR_FILE_NOT_FOUND));
    EXPECT_LT(::GetTickCount64() - begin, 1000u);
}

TEST(FileMove, RemovesAFolderWithAFileThatIsHeldForAMoment) {
    const test::TempDir t;
    const auto dir = t.path / "run";
    std::filesystem::create_directories(dir / "sub");
    write(dir / "sub" / "server.exe", "x");
    unique_file held = hold(dir / "sub" / "server.exe");
    ASSERT_TRUE(held);
    std::jthread release([&] {
        ::Sleep(200);
        held.reset();
    });
    EXPECT_FALSE(remove_folder(dir));
    EXPECT_FALSE(std::filesystem::exists(dir));
}

TEST(FileMove, AFolderHeldForGoodIsReportedAndAMissingOneIsNot) {
    const test::TempDir t;
    const auto dir = t.path / "run";
    std::filesystem::create_directories(dir);
    write(dir / "server.exe", "x");
    const unique_file held = hold(dir / "server.exe");
    ASSERT_TRUE(held);
    EXPECT_TRUE(remove_folder(dir));
    EXPECT_TRUE(std::filesystem::exists(dir / "server.exe"));
    EXPECT_FALSE(remove_folder(t.path / "none"));
}

}  // namespace
}  // namespace wb
