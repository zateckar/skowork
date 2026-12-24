#include "platform/move_file.h"

namespace wb {

bool move_file(const std::filesystem::path& from, const std::filesystem::path& to, DWORD flags) {
    constexpr int kAttempts = 40;
    constexpr DWORD kPauseMs = 50;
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

}  // namespace wb
