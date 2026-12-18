#include "Transport.hpp"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <poll.h>
#include <stdexcept>
#include <system_error>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace fasevul {
namespace {
[[noreturn]] void fail(const char *what) {
    throw std::system_error(errno, std::generic_category(), what);
}

// Request field widths in src/htp.hpp order, excluding opcode and hart ID.
struct Widths { unsigned first, second; };
constexpr Widths widths[] = {
    {0,0}, {0,0}, {0,0}, {2,5}, {6,0}, {0,0}, {2,5}, {0,0},
    {2,0}, {2,8}, {6,0}, {6,8}, {5,0}, {5,8}, {5,0}, {5,5},
    {0,0}, {0,0}, {6,0}, {0,0}, {5,0}
};
static_assert(std::size(widths) == unsigned(Op::PageZero) + 1);
} // namespace

uint64_t get_le(const uint8_t *data, unsigned width) {
    uint64_t value = 0;
    for (unsigned i = 0; i < width; ++i) value |= uint64_t(data[i]) << (8*i);
    return value;
}

void Transport::put(uint64_t value, unsigned width) {
    for (unsigned i = 0; i < width; ++i) output.push_back(uint8_t(value >> (8*i)));
}

Transport::~Transport() { close(); }

void Transport::close() {
    if (peer >= 0) ::close(peer);
    peer = -1;
    input.clear();
    output.clear();
    consumed = sent = 0;
    eof = false;
}

void Transport::open() {
    close();
    const char *path = std::getenv("FASE_SOCKET");
    sockaddr_un address{};
    if (!path || !*path || std::strlen(path) >= sizeof(address.sun_path))
        throw std::runtime_error("Set FASE_SOCKET to a valid Unix socket path");
    address.sun_family = AF_UNIX;
    std::strcpy(address.sun_path, path);
    int listener = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (listener < 0) fail("FASE socket");
    // Never unlink a pre-existing file. A simulation accepts one runtime.
    if (::bind(listener, reinterpret_cast<sockaddr *>(&address), sizeof(address)) < 0) {
        int error = errno;
        ::close(listener);
        throw std::system_error(error, std::generic_category(), "FASE bind");
    }
    if (::listen(listener, 1) == 0) {
        do { peer = ::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK); }
        while (peer < 0 && errno == EINTR);
    }
    int error = errno;
    ::close(listener);
    ::unlink(path);
    if (peer < 0) throw std::system_error(error, std::generic_category(), "FASE listen/accept");
}

// process_frames sends a whole batch before reading any replies. Keep both
// directions progressing even when the return stream fills the socket buffer.
void Transport::pump(bool wait) {
    if (eof) return;
    if (wait) {
        pollfd p{peer, short(POLLIN | (sent < output.size() ? POLLOUT : 0)), 0};
        while (::poll(&p, 1, -1) < 0) if (errno != EINTR) fail("FASE poll");
    }
    while (sent < output.size()) {
        auto n = ::send(peer, output.data()+sent, output.size()-sent, MSG_NOSIGNAL);
        if (n > 0) sent += size_t(n);
        else if (n < 0 && errno == EINTR) continue;
        else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        else fail("FASE send");
    }
    if (sent == output.size()) { output.clear(); sent = 0; }
    if (consumed && consumed * 2 >= input.size()) {
        input.erase(input.begin(), input.begin()+consumed);
        consumed = 0;
    }
    uint8_t bytes[8192];
    auto n = ::recv(peer, bytes, sizeof(bytes), 0);
    if (n > 0) input.insert(input.end(), bytes, bytes+n);
    else if (n == 0) {
        if (input.size() != consumed) throw std::runtime_error("FASE EOF with unread frame data");
        eof = true;
    } else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) fail("FASE recv");
}

bool Transport::receive(Frame &frame) {
    if (consumed == input.size()) return false;
    auto p = input.data()+consumed;
    if (*p >= std::size(widths)) throw std::runtime_error("Invalid FASE UDS opcode");
    auto [a,b] = widths[*p];
    Op op = Op(*p);
    bool id = op != Op::Next && op != Op::Clock;
    size_t size = 1 + id + a + b + (op == Op::PageWrite ? 4096 : 0);
    if (input.size()-consumed < size) return false;
    frame.op = op;
    frame.hart = id ? p[1] : 0;
    auto args = p + 1 + id;
    frame.x1 = get_le(args, a);
    frame.x2 = get_le(args+a, b);
    if (op == Op::PageWrite) frame.page.assign(args+a, args+a+4096);
    consumed += size;
    return true;
}
} // namespace fasevul
