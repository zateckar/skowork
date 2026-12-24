#include "platform/move_file.h"

namespace wb {

namespace {
constexpr int kAttempts = 40;
constexpr DWORD kPauseMs = 50;
}  // namespace

bool move_file(const std::filesystem::path& from, const std::filesystem::path& to, DWORD flags) {
    for (int attempt = 1;; ++attempt) {
        if (::MoveFileExW(from.c_str(), to.c_str(), flags)) return true;
        const DWORD e = ::GetLastError();
        if (attempt == kAttempts || (e != ERROR_ACCESS_DENIED && e != ERROR_SHARING_VIOLATION)) {
            ::SetLastError(e);
            return false;
        }
        ::Sleep(kPauseMs);
    }
}

std::error_code remove_folder(const std::filesystem::path& dir) {
    for (int attempt = 1;; ++attempt) {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        // A file that is still open but already deleted leaves its folder "not empty" until it is closed.
        const bool held = ec.value() == ERROR_ACCESS_DENIED || ec.value() == ERROR_SHARING_VIOLATION || ec.value() == ERROR_DIR_NOT_EMPTY;
        if (!ec || !held || attempt == kAttempts) return ec;
        ::Sleep(kPauseMs);
    }
}

}  // namespace wb
