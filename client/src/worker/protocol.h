// The contract between the core process and skowork-worker.exe that both sides compile against (client/desktop-host
// Worker Memory Budgets).
#pragma once

namespace wb::worker {

// The exit code a worker uses when an allocation fails, i.e. its job's memory budget was hit.
inline constexpr unsigned long kResourceLimitExit = 0xE0000001;

}  // namespace wb::worker
