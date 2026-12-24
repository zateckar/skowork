// Moves and replacements of files and folders that ride out a scanner.
#pragma once

#include "platform/win.h"

#include <filesystem>

namespace wb {

// MoveFileExW, tried again for up to 2 seconds while the file is held: Defender or the search indexer opens a newly
// written file for a moment, and Windows then refuses the move with "access denied" or a sharing violation. On failure
// GetLastError() gives the reason.
bool move_file(const std::filesystem::path& from, const std::filesystem::path& to, DWORD flags);

}  // namespace wb
