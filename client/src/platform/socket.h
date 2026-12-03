// Winsock helpers: one process-wide WSAStartup and an owning SOCKET (design D2a: in-house RAII instead of WIL).
#pragma once

#include <winsock2.h>
#include <ws2tcpip.h>

#include "platform/win.h"

namespace wb {

// Starts Winsock 2.2 once per process (balanced by WSACleanup at exit). False when Winsock is unavailable.
bool ensure_winsock();

struct socket_traits {
    using type = SOCKET;
    static SOCKET invalid() noexcept { return INVALID_SOCKET; }
    static void close(SOCKET s) noexcept { ::closesocket(s); }
};
using unique_socket = unique_res<socket_traits>;

}  // namespace wb
