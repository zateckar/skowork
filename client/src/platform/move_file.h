// Moves, replacements and removals of files and folders that ride out a scanner.
#pragma once

#include "platform/win.h"

#include <filesystem>
#include <system_error>

namespace wb {

// MoveFileExW, tried again for up to 2 seconds while the file is held: Defender or the search indexer opens a newly
// written file for a moment, and Windows then refuses the move with "access denied" or a sharing violation. On failure
// GetLastError() gives the reason.
bool move_file(const std::filesystem::path& from, const std::filesystem::path& to, DWORD flags);

// Removes the folder and all it holds, tried again in the same way; a program that has just ended can hold its files for
// a moment too. A folder that does not exist is a success.
std::error_code remove_folder(const std::filesystem::path& dir);

}  // namespace wb
