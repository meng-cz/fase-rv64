#pragma once

#include "Transport.hpp"
#include <array>
#include <deque>

namespace fasevul {

enum class Kind { Idle, Read, Write, Inject };
struct Action {
    Kind kind{};
    unsigned hart{};
    uint8_t reg{};
    uint64_t value{};
    bool nowait{};
};

class Controller {
public:
    void start(unsigned cores, bool sv48, bool hard_fp, bool pmp);
    Action step(const bool *initialized, const uint8_t *priv, const bool *busy);
    void accept(uint64_t data);
    bool disconnected() const { return link.disconnected(); }
    bool stopped(unsigned i) const;
    bool interrupt(unsigned i) const { return harts[i].irq; }
    bool draining(unsigned i) const { return drain && i == target; }
private:
    enum class Phase { Halted, Returning, User, Trapped, Halting };
    struct Hart {
        Phase phase = Phase::Halted;
        bool irq = false;
        uint64_t ticks = 0;
        std::array<uint64_t,4> masks{};
        unsigned cursor = 0;
    };
    enum class State { Boot, Idle, Reply, WaitEvent, ReadEvent, ResumeFutex };
    struct Step {
        Kind kind;
        uint8_t reg;
        uint64_t value;
        int slot;
    };
    Transport link;
    std::vector<Hart> harts;
    std::deque<unsigned> events;
    std::deque<Step> steps;
    // Slots 0..2 hold saved GPRs, 3..8 hold results, 9..520 hold page words.
    std::array<uint64_t,521> scratch{};
    Frame frame;
    unsigned target = 0, boot = 0;
    bool sv48 = false, fp = true, pmp = false, drain = false;
    uint64_t ticks = 0;
    State state = State::Boot;
    void read(uint8_t reg, int slot);
    void write(uint8_t reg, uint64_t value);
    void restore(uint8_t reg, int slot);
    void inject(uint32_t inst);
    void init_hart();
    void redirect(uint64_t pc);
    void memory();
    void dispatch();
    void reply();
    void event();
};
} // namespace fasevul
