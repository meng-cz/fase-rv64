#include "Controller.hpp"
#include <algorithm>
#include <stdexcept>

namespace fasevul {
namespace {
constexpr uint32_t MRET = 0x30200073, FENCE = 0x0330000f;
constexpr uint32_t csr(unsigned address, unsigned op, unsigned rd, unsigned rs) {
    return (address << 20) | (rs << 15) | (op << 12) | (rd << 7) | 0x73;
}
constexpr uint32_t ld(unsigned base, unsigned offset) {
    return (offset << 20) | (base << 15) | (3 << 12) | (6 << 7) | 3; // ld x6, offset(base)
}
constexpr uint32_t sd(unsigned offset) {
    return ((offset >> 5) << 25) | (6 << 20) | (5 << 15) | (3 << 12) | ((offset & 31) << 7) | 0x23;
}
} // namespace

void Controller::start(unsigned cores, bool use_sv48, bool hard_fp, bool use_pmp) {
    if (!cores || cores > 128) throw std::runtime_error("FASE CORES must be in 1..128");
    sv48 = use_sv48;
    fp = hard_fp;
    pmp = use_pmp;
    harts.assign(cores, Hart{});
    events.clear();
    steps.clear();
    state = State::Boot;
    target = boot = 0;
    ticks = 0;
    drain = false;
    link.open();
}

bool Controller::stopped(unsigned i) const {
    return harts[i].phase != Phase::User && harts[i].phase != Phase::Returning;
}

void Controller::read(uint8_t reg, int slot) { steps.push_back({Kind::Read, reg, 0, slot}); }
void Controller::write(uint8_t reg, uint64_t data) { steps.push_back({Kind::Write, reg, data, -1}); }
void Controller::restore(uint8_t reg, int slot) { steps.push_back({Kind::Write, reg, 0, slot}); }
void Controller::inject(uint32_t inst) { steps.push_back({Kind::Inject, 0, inst, -1}); }

void Controller::init_hart() {
    read(5, 0);
    if (pmp) {
        write(5, sv48 ? 0xffffffffffffULL : 0x7fffffffffULL);
        inject(csr(0x3b0, 1, 0, 5)); // pmpaddr0
        write(5, 0x1f);
        inject(csr(0x3a0, 1, 0, 5)); // pmpcfg0
    }
    write(5, 1u << 11);
    inject(csr(0x304, 2, 0, 5)); // MEIE for HALT and ITR
    if (fp) {
        write(5, 1u << 13);
        inject(csr(0x300, 2, 0, 5));
    }
    restore(5, 0);
}

void Controller::redirect(uint64_t pc) {
    read(5, 0);
    write(5, pc);
    inject(csr(0x341, 1, 0, 5)); // mepc
    write(5, 3u << 11);
    inject(csr(0x300, 3, 0, 5)); // MPP = U
    if (fp) {
        write(5, 1u << 13);
        inject(csr(0x300, 2, 0, 5));
        inject(csr(0x003, 1, 0, 0)); // fcsr
    }
    inject(FENCE);
    restore(5, 0);
    inject(MRET);
}

void Controller::memory() {
    const auto op = frame.op;
    const bool page = op != Op::MemRead && op != Op::MemWrite;
    const bool copy = op == Op::PageCopy;
    const bool load = op == Op::PageRead || op == Op::MemRead;
    const uint64_t addr = page ? frame.x1 << 12 : frame.x1;
    if (addr & 7) throw std::runtime_error("FASE physical word must be aligned");
    read(5, 0);
    read(6, 1);
    if (copy) read(7, 2);
    if (op == Op::MemWrite || op == Op::PageSet) write(6, frame.x2);
    if (op == Op::PageZero) write(6, 0);
    // Two windows keep every LD/SD immediate in the positive 12-bit range.
    for (unsigned i = 0; i < (page ? 512u : 1u); ++i) {
        unsigned offset = (i % 256) * 8;
        if (!offset) {
            write(5, addr + i*8);
            if (copy) write(7, (frame.x2 << 12) + i*8);
        }
        if (load) {
            inject(ld(5, offset));
            read(6, 9+i);
        } else {
            if (copy) inject(ld(7, offset));
            if (op == Op::PageWrite) write(6, get_le(frame.page.data()+8*i, 8));
            inject(sd(offset));
        }
    }
    inject(FENCE);
    if (copy) restore(7, 2);
    restore(6, 1);
    restore(5, 0);
}

void Controller::dispatch() {
    target = frame.hart;
    if (target >= harts.size()) throw std::runtime_error("FASE hart out of range");
    auto &h = harts[target];
    state = State::Reply;
    const auto a = frame.x1, b = frame.x2;
    switch (frame.op) {
    case Op::Next: state = State::WaitEvent; break;
    case Op::Halt:
        std::erase(events, target);
        if (h.phase == Phase::User) {
            h.phase = Phase::Halting;
            h.irq = true;
        } else h.phase = Phase::Halted;
        break;
    case Op::Interrupt:
        if (h.phase == Phase::User) h.irq = true;
        break;
    case Op::Mmu:
        read(5, 0);
        write(5, (uint64_t(sv48 ? 9 : 8) << 60) | (a << 44) | b);
        inject(csr(0x180, 1, 0, 5));
        restore(5, 0);
        break;
    case Op::Redirect:
        if (h.phase != Phase::User) {
            std::erase(events, target);
            redirect(a);
        }
        break;
    case Op::Flush: inject(0x12000073); break;
    case Op::FlushAsid:
        read(5, 0); read(6, 1);
        write(5, b << 12); write(6, a);
        inject(0x12000073 | (6 << 20) | (b ? 5 << 15 : 0));
        restore(6, 1); restore(5, 0);
        break;
    case Op::SyncI: inject(0x0000100f); break;
    case Op::RegRead:
    case Op::RegWrite: {
        if (a >= (fp ? 64u : 32u)) throw std::runtime_error("Invalid FASE register");
        const bool load = frame.op == Op::RegRead;
        const auto reg = uint8_t(a);
        if (reg < 32) {
            if (load) read(reg, 3);
            else if (reg) write(reg, b);
        } else {
            const uint32_t freg = reg - 32;
            read(5, 0);
            if (load) {
                inject(0xe20002d3 | (freg << 15)); // fmv.x.d x5, fn
                read(5, 3);
            } else {
                write(5, b);
                inject(0xf2028053 | (freg << 7)); // fmv.d.x fn, x5
            }
            restore(5, 0);
        }
        break;
    }
    case Op::MemRead: case Op::MemWrite: case Op::PageRead: case Op::PageSet:
    case Op::PageWrite: case Op::PageCopy: case Op::PageZero:
        memory();
        break;
    case Op::Clock: case Op::UserClock: break;
    case Op::FutexSet:
        if (std::find(h.masks.begin(), h.masks.end(), a) == h.masks.end())
            h.masks[h.cursor++ % h.masks.size()] = a;
        break;
    case Op::FutexClear:
        h.masks.fill(0);
        h.cursor = 0;
        break;
    }
    if (!steps.empty() && h.phase == Phase::User)
        throw std::runtime_error("FASE operation requires a trapped or halted hart");
}

void Controller::reply() {
    link.put(uint8_t(frame.op), 1);
    switch (frame.op) {
    case Op::Clock: link.put(ticks, 8); break;
    case Op::UserClock: link.put(harts[target].ticks, 8); break;
    case Op::RegRead: link.put(scratch[3], 8); break;
    case Op::MemRead: link.put(scratch[9], 8); break;
    case Op::PageRead:
        for (unsigned i = 0; i < 512; ++i) link.put(scratch[9+i], 8);
        break;
    default: break;
    }
    state = State::Idle;
}

void Controller::event() {
    const auto &masks = harts[target].masks;
    const bool ecall = scratch[3] == 8;
    const auto address = scratch[7];
    if (ecall && scratch[6] == 98 && (scratch[8] & 127) == 1 && address &&
        std::find(masks.begin(), masks.end(), address) != masks.end()) {
        // A masked FUTEX_WAKE has no waiters. Return zero and skip the ECALL.
        write(10, 0);
        redirect(scratch[4] + 4);
        state = State::ResumeFutex;
        return;
    }
    link.put(uint8_t(Op::Next), 1);
    link.put(target, 1);
    link.put(scratch[3], 1);
    link.put(scratch[4], 6);
    link.put(ecall ? scratch[6] : scratch[5], 6);
    state = State::Idle;
}

Action Controller::step(const bool *initialized, const uint8_t *priv, const bool *busy) {
    ++ticks;
    bool all_halted = true, running = false;
    for (unsigned i = 0; i < harts.size(); ++i) {
        auto &h = harts[i];
        if (!initialized[i]) continue;
        if (priv[i] == 0) {
            ++h.ticks;
            if (h.phase == Phase::Returning) h.phase = Phase::User;
        } else if (h.phase == Phase::User || h.phase == Phase::Halting) {
            if (priv[i] != 3) throw std::runtime_error("FASE expects user traps to enter M mode");
            h.irq = false;
            if (h.phase == Phase::User) {
                events.push_back(i);
                h.phase = Phase::Trapped;
            } else h.phase = Phase::Halted;
        }
        all_halted &= h.phase == Phase::Halted;
        running |= h.phase == Phase::User || h.phase == Phase::Returning || h.phase == Phase::Halting;
    }
    // MRET is acknowledged at the privilege transition. Waiting for the
    // pipeline to become idle here could wait forever on a busy user thread.
    if (harts[target].phase == Phase::Returning) return {};
    if (drain) {
        if (busy[target]) return {};
        drain = false;
    }
    if (steps.empty()) {
        switch (state) {
        case State::Boot:
            if (boot == harts.size()) state = State::Idle;
            else if (initialized[boot]) { target = boot++; init_hart(); }
            break;
        case State::Idle:
            if (!link.receive(frame)) {
                link.pump(false);
                if (!link.receive(frame)) {
                    if (!running && !link.disconnected()) link.pump(true);
                    return {};
                }
            }
            dispatch();
            break;
        case State::Reply:
            if (harts[target].phase != Phase::Halting) {
                reply();
                link.pump(false);
            }
            break;
        case State::ResumeFutex: state = State::WaitEvent; break;
        case State::WaitEvent:
            if (!events.empty()) {
                target = events.front();
                events.pop_front();
                read(5, 0);
                for (int i = 0; i < 3; ++i) {
                    constexpr unsigned addresses[] = {0x342, 0x341, 0x343};
                    inject(csr(addresses[i], 2, 5, 0));
                    read(5, 3+i);
                }
                restore(5, 0);
                read(17, 6); read(10, 7); read(11, 8);
                state = State::ReadEvent;
            } else if (all_halted) {
                link.put(uint8_t(Op::Next), 1);
                link.put(255, 1);
                link.put(0, 1); link.put(0, 6); link.put(0, 6);
                state = State::Idle;
                link.pump(false);
            } else if (!(ticks % 256)) link.pump(false);
            break;
        case State::ReadEvent:
            event();
            link.pump(false);
            break;
        }
    }
    if (steps.empty() || !initialized[target] || busy[target]) return {};
    const auto &s = steps.front();
    uint64_t value = s.kind == Kind::Write && s.slot >= 0 ? scratch[s.slot] : s.value;
    return {s.kind, target, s.reg, value, s.kind == Kind::Inject && value == MRET};
}

void Controller::accept(uint64_t data) {
    auto s = steps.front();
    steps.pop_front();
    if (s.kind == Kind::Read) scratch[s.slot] = data;
    else if (s.kind == Kind::Inject && s.value == MRET) harts[target].phase = Phase::Returning;
    else drain = true;
}
} // namespace fasevul
