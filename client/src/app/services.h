// The services that modules share across modules and threads (restructure-client-composition D4). A module fills its
// slots when it starts and clears them in stop(). Readers call get() and hold the result for the length of their call.
#pragma once

#include "app/service_slot.h"

namespace wb {

struct Services {
    // Slots are added here as each capability moves into its module (restructure-client-composition task 3.2).
};

}  // namespace wb
