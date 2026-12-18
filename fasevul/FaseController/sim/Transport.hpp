#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

namespace fasevul {

// The UDS protocol transfers whole 4 KiB pages. The UART chunk bits and
// diagnostic opcode 30 are not part of UDSocketAdapter's wire format.
enum class Op : uint8_t {
    Next, Halt, Interrupt, Mmu, Redirect, Flush, FlushAsid, SyncI,
    RegRead, RegWrite, MemRead, MemWrite, PageRead, PageSet, PageWrite,
    PageCopy, Clock, UserClock, FutexSet, FutexClear, PageZero
};

struct Frame {
    Op op{};
    unsigned hart{};
    uint64_t x1{}, x2{};
    std::vector<uint8_t> page;
};

uint64_t get_le(const uint8_t *data, unsigned width);

class Transport {
public:
    Transport() = default;
    ~Transport();
    Transport(const Transport &) = delete;
    Transport &operator=(const Transport &) = delete;
    void open();
    void close();
    void pump(bool wait);
    bool receive(Frame &frame);
    void put(uint64_t value, unsigned width);
    bool disconnected() const { return eof; }
private:
    int peer = -1;
    bool eof = false;
    std::vector<uint8_t> input, output;
    std::size_t consumed = 0, sent = 0;
};

} // namespace fasevul
