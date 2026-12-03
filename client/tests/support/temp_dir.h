// A scratch directory for one test, removed with its contents when the scope ends.
#pragma once

#include <atomic>
#include <filesystem>
#include <random>
#include <string>
#include <string_view>
#include <system_error>

namespace wb::test {

class TempDir {
public:
    // Creates <base>/<prefix><random>; `base` defaults to the system temporary directory.
    explicit TempDir(std::string_view prefix = "skowork-test-",
                     const std::filesystem::path& base = std::filesystem::temp_directory_path()) {
        static std::atomic<unsigned> counter{0};
        std::random_device rd;
        const std::string name = std::string(prefix) + std::to_string(rd()) + "-" + std::to_string(counter++);
        path = base / std::filesystem::path(name);
        std::filesystem::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    std::filesystem::path path;
};

}  // namespace wb::test
