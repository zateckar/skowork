#include "platform/socket.h"

namespace wb {

bool ensure_winsock() {
    struct Wsa {
        bool ok = false;
        Wsa() {
            WSADATA d;
            ok = ::WSAStartup(MAKEWORD(2, 2), &d) == 0;
        }
        ~Wsa() {
            if (ok) ::WSACleanup();
        }
        Wsa(const Wsa&) = delete;
        Wsa& operator=(const Wsa&) = delete;
    };
    static const Wsa wsa;
    return wsa.ok;
}

}  // namespace wb
