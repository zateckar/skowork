// RAII for WinHTTP handles, shared by the HTTP client and the WebSocket client.
#pragma once

#include "platform/win.h"

#include <winhttp.h>

namespace wb {

struct hinternet_traits {
    using type = HINTERNET;
    static HINTERNET invalid() noexcept { return nullptr; }
    static void close(HINTERNET h) noexcept { ::WinHttpCloseHandle(h); }
};
using unique_hinternet = unique_res<hinternet_traits>;

}  // namespace wb
