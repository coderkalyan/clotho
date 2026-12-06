#pragma once

// Value stability: which signals keep their value over a run, observed by
// sampling instance state at time-step boundaries (docs/design/feedback.md,
// "Value stability"). The profile only predicts; what speculates on it guards.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace clotho::ir::stability {

// A signal as the code of its unit names it: every instance of a unit has one
// state layout, so (unit, byte offset) is the same in each.
struct Key {
    std::string unit;
    std::string signal;
    uint32_t    offset = 0;
    uint32_t    bytes  = 0;
};

// One sampled slot: `bytes` at `offset` in state global `state` (an index into
// Layout::states), an instance of `key`.
struct Row {
    uint32_t state  = 0;
    uint32_t offset = 0;
    uint32_t bytes  = 0;
    uint32_t key    = 0;
};

// The constant array of every sampled state global's address, in the order of
// Layout::states, that the root module defines for the host to look up.
inline constexpr const char* kStatesSymbol = "clotho.stability.states";

// What the backend states: the keys, the state globals (by name, for people)
// and every instance's slot of each key.
struct Layout {
    std::vector<Key>         keys;
    std::vector<std::string> states;
    std::vector<Row>         rows;
};

class Sampler {
public:
    // `bases[s]` is the address of `layout.states[s]`. With `period`, every
    // interval is drawn around it; without, it adapts to the overhead budget.
    Sampler(const Layout& layout, std::vector<const uint8_t*> bases, std::optional<uint64_t> period);

    // At every time-step boundary; `now` is the step's simulation time.
    void step(uint64_t now);

    // The report (feedback.md, "Value stability").
    std::string report() const;

    // Experiment (ir/SpecSites.h): the simulation time of the sample that last saw
    // row `row` change, or nothing when none has.
    std::optional<uint64_t> last_change_time(uint32_t row) const;

private:
    void     sample(uint64_t now);
    uint64_t next_interval();

    const Layout&               layout_;
    std::vector<const uint8_t*> addrs_; // per row
    std::vector<uint64_t>       at_;    // per row: offset of its copy in snap_
    std::vector<uint8_t>        snap_;
    std::vector<uint64_t>       changes_;      // per row
    std::vector<uint64_t>       last_change_;  // per row: sample index, or ~0 for never
    std::vector<uint64_t>       last_time_of_; // per row: simulation time of that sample
    std::optional<uint64_t>     fixed_;

    uint64_t steps_       = 0;
    uint64_t next_        = 0; // the step that samples next
    uint64_t period_      = 1;
    uint64_t samples_     = 0;
    uint64_t rng_         = 0x9e3779b97f4a7c15ull;
    uint64_t last_end_ns_ = 0; // steady clock at the end of the previous sample
    uint64_t last_step_   = 0; // steps_ at the end of the previous sample
    uint64_t sample_ns_   = 0; // total time spent sampling
    uint64_t first_time_  = 0;
    uint64_t last_time_   = 0;
};

} // namespace clotho::ir::stability
