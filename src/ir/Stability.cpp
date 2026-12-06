// Value stability sampler (docs/design/feedback.md, "Value stability").

#include "Stability.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <map>
#include <tuple>

namespace clotho::ir::stability {

namespace {

// The share of simulation time sampling may take. A design parameter: the
// interval follows from it and the measured cost of one sample.
constexpr double kBudget = 0.01;

constexpr uint64_t kNever = ~0ull;

uint64_t now_ns() {
    return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count());
}

// splitmix64: a fixed seed, so a run samples at the same steps every time.
uint64_t next_random(uint64_t& state) {
    uint64_t z = (state += 0x9e3779b97f4a7c15ull);
    z          = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z          = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

} // namespace

Sampler::Sampler(const Layout& layout, std::vector<const uint8_t*> bases, std::optional<uint64_t> period)
  : layout_(layout)
  , fixed_(period) {
    assert(bases.size() == layout.states.size() && "one address per state global");
    const size_t n = layout.rows.size();
    addrs_.resize(n);
    at_.resize(n);
    uint64_t total = 0;
    for (size_t i = 0; i < n; ++i) {
        addrs_[i] = bases[layout.rows[i].state] + layout.rows[i].offset;
        at_[i]    = total;
        total += layout.rows[i].bytes;
    }
    snap_.resize(total);
    changes_.assign(n, 0);
    last_change_.assign(n, kNever);
    last_time_of_.assign(n, 0);
    period_ = fixed_.value_or(1);
    // The first boundary takes the snapshot the later samples compare against.
    next_ = 1;
}

void Sampler::step(uint64_t now) {
    ++steps_;
    if (steps_ < next_) {
        return;
    }
    sample(now);
    next_ = steps_ + next_interval();
}

// Uniform over [period/2, period*3/2], at least one step: the jitter keeps the
// samples out of phase with a signal that changes periodically.
uint64_t Sampler::next_interval() {
    const uint64_t lo = std::max<uint64_t>(period_ / 2, 1);
    const uint64_t hi = std::max(period_ + period_ / 2, lo);
    return lo + next_random(rng_) % (hi - lo + 1);
}

void Sampler::sample(uint64_t now) {
    const uint64_t t0 = now_ns();
    const size_t   n  = addrs_.size();
    if (samples_ == 0) {
        first_time_ = now;
        for (size_t i = 0; i < n; ++i) {
            std::memcpy(snap_.data() + at_[i], addrs_[i], layout_.rows[i].bytes);
        }
    } else {
        for (size_t i = 0; i < n; ++i) {
            uint8_t* const copy  = snap_.data() + at_[i];
            const uint32_t bytes = layout_.rows[i].bytes;
            if (std::memcmp(copy, addrs_[i], bytes) != 0) {
                ++changes_[i];
                last_change_[i]  = samples_;
                last_time_of_[i] = now;
                std::memcpy(copy, addrs_[i], bytes);
            }
        }
    }
    last_time_        = now;
    const uint64_t t1 = now_ns();
    sample_ns_ += t1 - t0;
    if (!fixed_ && samples_ > 0 && steps_ > last_step_) {
        // Simulation time per step over the interval just ended, and this sample's
        // cost, give the interval that keeps sampling within the budget.
        const double per_step = static_cast<double>(t0 - last_end_ns_) / static_cast<double>(steps_ - last_step_);
        const double want     = static_cast<double>(t1 - t0) / (kBudget * std::max(per_step, 1.0));
        period_               = std::max<uint64_t>(static_cast<uint64_t>(want) + 1, 1);
    }
    ++samples_;
    last_end_ns_ = t1;
    last_step_   = steps_;
}

std::optional<uint64_t> Sampler::last_change_time(uint32_t row) const {
    if (last_change_[row] == kNever) {
        return std::nullopt;
    }
    return last_time_of_[row];
}

std::string Sampler::report() const {
    // Per key: instances, changes over all of them, and the latest change any
    // instance had (the sample that saw it and that sample's time).
    struct Agg {
        uint64_t instances = 0;
        uint64_t changes   = 0;
        uint64_t last      = kNever;
        uint64_t time      = 0;
    };
    std::vector<Agg> agg(layout_.keys.size());
    for (size_t i = 0; i < layout_.rows.size(); ++i) {
        Agg& a = agg[layout_.rows[i].key];
        ++a.instances;
        a.changes += changes_[i];
        if (last_change_[i] != kNever && (a.last == kNever || last_change_[i] > a.last)) {
            a.last = last_change_[i];
            a.time = last_time_of_[i];
        }
    }
    std::vector<uint32_t> order(layout_.keys.size());
    for (uint32_t k = 0; k < order.size(); ++k) {
        order[k] = k;
    }
    std::ranges::sort(order, [&](uint32_t a, uint32_t b) {
        const Key& x = layout_.keys[a];
        const Key& y = layout_.keys[b];
        return std::tie(x.unit, x.offset) < std::tie(y.unit, y.offset);
    });
    std::string out = "clotho-stability 0\n";
    char        buf[512];
    std::snprintf(buf,
                  sizeof buf,
                  "samples %" PRIu64 " steps %" PRIu64 " time %" PRIu64 "..%" PRIu64 " sampling-ms %.3f\n",
                  samples_,
                  steps_,
                  first_time_,
                  last_time_,
                  static_cast<double>(sample_ns_) / 1e6);
    out += buf;
    for (const uint32_t k : order) {
        const Key&        key    = layout_.keys[k];
        const Agg&        a      = agg[k];
        const std::string stable = a.last == kNever ? std::string("always") : std::to_string(samples_ - 1 - a.last);
        const std::string last   = a.last == kNever ? std::string("never") : std::to_string(a.time);
        std::snprintf(buf,
                      sizeof buf,
                      "%s %s instances %" PRIu64 " changes %" PRIu64 " stable %s last %s\n",
                      key.unit.c_str(),
                      key.signal.c_str(),
                      a.instances,
                      a.changes,
                      stable.c_str(),
                      last.c_str());
        out += buf;
    }
    return out;
}

} // namespace clotho::ir::stability
