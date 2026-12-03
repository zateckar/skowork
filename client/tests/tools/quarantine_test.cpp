// Direct tests of the Managed Downloads quarantine (client/core-tools) and of the sandboxed extractor's refusals before
// any worker starts (add-core-tools-and-mcp design D3, D4). The end-to-end paths are covered by web_test and
// extract_win_test.
#include "platform/win.h"
#include "sandbox/sandbox.h"
#include "support/runtime_harness.h"
#include "tools/extractor.h"
#include "tools/quarantine.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>

using namespace wb;
using namespace wb::tools;
namespace fs = std::filesystem;

namespace {

std::string slurp(const std::wstring& path) {
    std::ifstream f(fs::path(path), std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

}  // namespace

TEST(Quarantine, SavesWithTheMarkOfTheWebInANewFolder) {
    TempRoot t;
    const std::string dir = narrow((t.path / L"q" / L"nested").wstring());
    auto r = quarantine_save(dir, "report.pdf", "PDFBYTES", "https://example.test/r.pdf", "https://example.test/list");
    ASSERT_TRUE(r) << r.error().message;
    EXPECT_EQ(r->size, 8u);
    const fs::path saved(widen(r->path));
    EXPECT_EQ(saved.parent_path(), fs::path(widen(dir)));
    const std::string name = narrow(saved.filename().wstring());
    EXPECT_EQ(name.substr(name.size() - 11), "-report.pdf") << name;
    EXPECT_EQ(slurp(saved.wstring()), "PDFBYTES");
    EXPECT_EQ(slurp(saved.wstring() + L":Zone.Identifier"),
              "[ZoneTransfer]\r\nZoneId=3\r\nReferrerUrl=https://example.test/list\r\nHostUrl=https://example.test/r.pdf\r\n");
}

TEST(Quarantine, NeverOverwritesAndKeepsTheExtension) {
    TempRoot t;
    const std::string dir = narrow(t.path.wstring());
    std::vector<std::string> names;
    for (int i = 0; i < 3; ++i) {
        auto r = quarantine_save(dir, "a.zip", std::to_string(i), "https://example.test/a.zip");
        ASSERT_TRUE(r) << r.error().message;
        names.push_back(narrow(fs::path(widen(r->path)).filename().wstring()));
        EXPECT_EQ(slurp(widen(r->path)), std::to_string(i));
    }
    // All three saved in the same second share the timestamp prefix, so the later ones are numbered before the extension.
    // (A second boundary between calls gives a fresh prefix instead; either way no file is overwritten.)
    EXPECT_NE(names[0], names[1]);
    EXPECT_NE(names[1], names[2]);
    EXPECT_NE(names[0], names[2]);
    for (const auto& n : names) EXPECT_EQ(n.substr(n.size() - 4), ".zip") << n;
}

TEST(Quarantine, NoHostUrlLineWithoutASource) {
    TempRoot t;
    auto r = quarantine_save(narrow(t.path.wstring()), "", "x", "");
    ASSERT_TRUE(r);
    EXPECT_EQ(narrow(fs::path(widen(r->path)).filename().wstring()).substr(16), "download");
    EXPECT_EQ(slurp(widen(r->path) + L":Zone.Identifier"), "[ZoneTransfer]\r\nZoneId=3\r\n");
}

TEST(Quarantine, AFileInPlaceOfTheFolderIsAnError) {
    TempRoot t;
    fs::create_directories(t.path);
    { std::ofstream(t.path / L"blocker") << "x"; }
    auto r = quarantine_save(narrow((t.path / L"blocker").wstring()), "a.txt", "x", "https://example.test/");
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, "io");
}

TEST(Quarantine, DownloadNameForms) {
    EXPECT_EQ(download_name("attachment; filename=plain.txt; size=3", "https://h/x"), "plain.txt");
    EXPECT_EQ(download_name("ATTACHMENT; FILENAME=\"Upper.txt\"", "https://h/x"), "Upper.txt");
    EXPECT_EQ(download_name("inline", "https://h/dir/file.csv#part"), "file.csv");
    EXPECT_EQ(download_name("", "not a url"), "download");
    // The name is only suggested: the caller makes it safe.
    EXPECT_EQ(safe_file_name(download_name("attachment; filename=\"..\\x.bat\"", "https://h/")), "_x.bat");
}

TEST(SandboxExtractor, RefusesBeforeAnyWorkerStarts) {
    runtime::ToolContext ctx;
    SandboxExtractorOptions none;
    auto r = sandbox_extractor(none)("pdf", "x", ctx);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, "unavailable");

    sandbox::Sandbox box;
    SandboxExtractorOptions o;
    o.sandbox = &box;
    o.worker_exe = fs::path(L"C:\\nowhere") / L"skowork-worker.exe";
    for (const char* kind : {"PDF", "../pdf", "pdf --role x", "docx\""}) {
        auto k = sandbox_extractor(o)(kind, "x", ctx);
        ASSERT_FALSE(k) << kind;
        EXPECT_EQ(k.error().code, "unsupported") << kind;
    }
    // A worker that cannot be started is an extraction error, not a crash of the caller.
    auto missing = sandbox_extractor(o)("pdf", "x", ctx);
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code, "extract_failed");
    EXPECT_NE(missing.error().message.find("could not be started"), std::string::npos) << missing.error().message;
}
