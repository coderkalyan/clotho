// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// $random, $urandom, the distribution functions and process random state.

#include "RandcOrder.h"
#include "RuntimeInternal.h"

using namespace rt_internal;

// LRM 18.14.4 leaves `set_randstate` with a foreign string undefined. Clotho reports
// it: silently seeding an arbitrary state would make a run irreproducible in a way
// nothing else in the design could explain.
extern "C" void rt_proc_randstate_bad(const rt_loc* site, uint64_t now) {
    std::string when;
    append_finish_time(when, now);
    fatal_report({ .kind     = ReportKind::Fatal,
                   .headline = "process::set_randstate() with a string it did not produce",
                   .loc      = site,
                   .notes    = { fmt::format("at {} the string was not 64 hex digits naming a generator state", when),
                                 "LRM 18.14.4 only defines a string obtained from get_randstate on this "
                                 "implementation" } });
}
namespace {

// ---- Random state of a thread (LRM 9.7, 18.14) ----

constexpr char kHexDigits[] = "0123456789abcdef";

int hex_value(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (c - 'a');
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + (c - 'A');
    }
    return -1;
}

} // namespace

extern "C" void rt_proc_randstate_get(rt_string* dst, const void* rng, const rt_alloc_site* site) {
    const auto* w = static_cast<const uint64_t*>(rng);
    char        buf[64];
    for (int k = 0; k < 4; ++k) {
        const uint64_t v = w[k];
        for (int d = 0; d < 16; ++d) {
            buf[(k * 16) + d] = kHexDigits[(v >> ((15 - d) * 4)) & 0xF];
        }
    }
    str_assign(dst, buf, sizeof(buf), site);
}

extern "C" void rt_proc_randstate_set(void* rng, const rt_string* s, const rt_loc* site, uint64_t now) {
    const char*    p = str_data(const_cast<rt_string*>(s));
    const uint64_t n = str_len(const_cast<rt_string*>(s));
    uint64_t       w[4]{};
    bool           ok = n == 64;
    for (uint64_t k = 0; ok && k < 64; ++k) {
        const int v = hex_value(p[k]);
        if (v < 0) {
            ok = false;
            break;
        }
        w[k / 16] = (w[k / 16] << 4) | static_cast<uint64_t>(v);
    }
    // All-zero is not a legal xoshiro256++ state: it is the generator's fixed point,
    // so every subsequent draw would be zero. get_randstate never produces it (the
    // seeding expansion cannot yield four zero words), so it can only come from a
    // string that was not one of ours.
    if (ok && (w[0] | w[1] | w[2] | w[3]) == 0) {
        ok = false;
    }
    if (!ok) {
        rt_proc_randstate_bad(site, now);
    }
    auto* dst = static_cast<uint64_t*>(rng);
    for (int k = 0; k < 4; ++k) {
        dst[k] = w[k];
    }
}
namespace {

// One draw of the Annex N `uniform(seed, INT32_MIN, INT32_MAX)`: a real in
// [-2^31, 2^31).
double rng_uniform(uint32_t& seed) {
    constexpr double d = 0.00000011920928955078125; // 2^-23
    constexpr double a = -2147483648.0;
    constexpr double b = 2147483647.0;
    if (seed == 0) {
        seed = 259341593u;
    }
    seed = 69069u * seed + 1u;
    const uint32_t stemp = (seed >> 9) | 0x3f800000u;
    double         c     = static_cast<double>(std::bit_cast<float>(stemp));
    c                    = c + c * d;
    return (b - a) * (c - 1.0) + a;
}

// A real draw truncated toward zero, limited to the int32 range. Annex N's C leaves
// the conversion of a larger value undefined, so it saturates, as rtl_dist_uniform
// keeps its result within its bounds (LRM 20.14.2). Not a number, which $dist_erlang
// computes for a mean of 0, gives 0.
int32_t saturate_int32(double v) {
    return std::isnan(v) ? 0 : static_cast<int32_t>(std::clamp(v, -2147483648.0, 2147483647.0));
}

// Annex N's conversion in rtl_dist_uniform and $random: truncate toward zero, and one
// lower for any negative value, integral or not. uniform() can slightly exceed its
// upper bound, so a draw over any range that ends near the largest integer can reach
// 2^31.
int32_t annex_floor(double r) {
    return saturate_int32(r >= 0 ? r : r - 1);
}

// One $random draw off `seed`: advance the generator (mutating `seed`) and take
// rtl_dist_uniform's INT32_MIN/INT32_MAX branch — renormalize the uniform across
// the full 32-bit span, then floor toward negative infinity.
int32_t rng_draw(uint32_t& seed) {
    double r = (rng_uniform(seed) + 2147483648.0) / 4294967295.0;
    r        = r * 4294967296.0 - 2147483648.0;
    return annex_floor(r);
}

} // namespace

extern "C" int32_t rt_random(void) {
    return rng_draw(g_random_seed);
}
namespace {

// -- Distribution routines (LRM §20.15.2) ----------------------------------------
//
// Implement the algorithms IEEE Std 1800-2023 Annex N defines, so the streams
// are identical to any conforming tool for a given seed. The float/double steps
// round, so (as with rng_uniform above) they follow the Annex's arithmetic step
// for step and are never reassociated — no fast-math. `dist_uniform_real` is the
// general two-argument `uniform(seed, start, end)`; rng_uniform above is its
// full-int32-span specialisation kept separate so the verified unseeded
// $random stream is untouched.

// Annex N `uniform(seed, start, end)`: advance the seed's 32-bit LCG once, use
// the high 23 bits of the new state as the mantissa of a float in [1, 2), and
// scale that into [start, end). A degenerate range draws over [0, 2^31 - 1].
// The state is a uint32_t, so the LCG wraps without signed overflow, and the
// float is assembled with std::bit_cast, as in rng_uniform.
double dist_uniform_real(int32_t* seed, int32_t start, int32_t end) {
    constexpr double epsilon = 0x1p-23;
    const bool       ordered = start < end;
    const double     low     = ordered ? static_cast<double>(start) : 0.0;
    const double     high    = ordered ? static_cast<double>(end) : 2147483647.0;

    uint32_t state = std::bit_cast<uint32_t>(*seed);
    if (state == 0) {
        state = 259341593u;
    }
    state = 69069u * state + 1u;
    *seed = std::bit_cast<int32_t>(state);

    double unit = static_cast<double>(std::bit_cast<float>((state >> 9) | 0x3f800000u));
    unit        = unit + unit * epsilon;
    return (high - low) * (unit - 1.0) + low;
}

// $dist_uniform: an integer in [start, end] from one real draw. The draw's span
// is widened by one at an end that is not already the int32 limit, so both
// endpoints are reachable, and the result is clamped back into the range.
int32_t rtl_dist_uniform(int32_t* seed, int32_t start, int32_t end) {
    if (start >= end) {
        return start;
    }
    if (end != INT32_MAX) {
        const int32_t upper = end + 1;
        const int32_t value = annex_floor(dist_uniform_real(seed, start, upper));
        return std::clamp(value, start, upper - 1);
    }
    if (start != INT32_MIN) {
        const int32_t lower = start - 1;
        const int32_t value = annex_floor(dist_uniform_real(seed, lower, end) + 1.0);
        return std::clamp(value, lower + 1, end);
    }
    const double unit = (dist_uniform_real(seed, start, end) + 2147483648.0) / 4294967295.0;
    return annex_floor(unit * 4294967296.0 - 2147483648.0);
}

// $dist_normal: the polar method. Draw points in the square until one lands
// strictly inside the unit circle, away from the origin, then scale it.
double dist_normal_real(int32_t* seed, int32_t mean, int32_t deviation) {
    double x, y, radius;
    do {
        x      = dist_uniform_real(seed, -1, 1);
        y      = dist_uniform_real(seed, -1, 1);
        radius = x * x + y * y;
    } while (radius >= 1.0 || radius == 0.0);
    const double gauss = x * std::sqrt(-2.0 * std::log(radius) / radius);
    return gauss * static_cast<double>(deviation) + static_cast<double>(mean);
}

// $dist_exponential: inverse transform of one draw in [0, 1).
double dist_exponential_real(int32_t* seed, int32_t mean) {
    const double u = dist_uniform_real(seed, 0, 1);
    return u == 0.0 ? 0.0 : -std::log(u) * mean;
}

// $dist_poisson: count the draws whose running product stays above e^-mean.
int32_t dist_poisson_int(int32_t* seed, int32_t mean) {
    const double limit   = std::exp(-static_cast<double>(mean));
    double       product = dist_uniform_real(seed, 0, 1);
    int32_t      count   = 0;
    while (limit < product) {
        ++count;
        product = dist_uniform_real(seed, 0, 1) * product;
    }
    return count;
}

// $dist_chi_square: an odd degree contributes one squared normal draw, and each
// further pair of degrees one doubled exponential draw.
double dist_chi_square_real(int32_t* seed, int32_t degrees) {
    double sum = 0.0;
    if (degrees % 2 != 0) {
        const double z = dist_normal_real(seed, 0, 1);
        sum            = z * z;
    }
    for (int32_t pair = 2; pair <= degrees; pair += 2) {
        sum = sum + 2 * dist_exponential_real(seed, 1);
    }
    return sum;
}

// $dist_t: a normal draw over the root of a chi-square draw per degree.
double dist_t_real(int32_t* seed, int32_t degrees) {
    const double chi   = dist_chi_square_real(seed, degrees);
    const double scale = std::sqrt(chi / static_cast<double>(degrees));
    return dist_normal_real(seed, 0, 1) / scale;
}

// $dist_erlang: the log of a product of k uniform draws, scaled by mean / k.
double dist_erlang_real(int32_t* seed, int32_t k, int32_t mean) {
    double product = 1.0;
    for (int32_t i = 1; i <= k; ++i) {
        product = product * dist_uniform_real(seed, 0, 1);
    }
    return -static_cast<double>(mean) * std::log(product) / static_cast<double>(k);
}

// Round-half-away-from-zero to int32, matching the reference rtl_dist_* wrappers.
int32_t dist_round(double r) {
    return saturate_int32(r >= 0 ? r + 0.5 : r - 0.5);
}

// Pack the updated seed (high 32) with the signed integer draw (low 32).
uint64_t dist_pack(int32_t seed, int32_t value) {
    return (static_cast<uint64_t>(static_cast<uint32_t>(seed)) << 32) |
           static_cast<uint32_t>(value);
}

} // namespace

extern "C" uint64_t rt_dist_uniform(int32_t seed, int32_t start, int32_t end) {
    const int32_t v = rtl_dist_uniform(&seed, start, end);
    return dist_pack(seed, v);
}

extern "C" uint64_t rt_dist_normal(int32_t seed, int32_t mean, int32_t deviation) {
    const int32_t v = dist_round(dist_normal_real(&seed, mean, deviation));
    return dist_pack(seed, v);
}

extern "C" uint64_t rt_dist_exponential(int32_t seed, int32_t mean) {
    // Reference guards: a non-positive parameter yields 0 (LRM §20.15.2). The
    // seed is still consumed by the guard's own path only when the routine runs;
    // matching the reference, a guarded call leaves the seed untouched.
    if (mean <= 0) {
        return dist_pack(seed, 0);
    }
    const int32_t v = dist_round(dist_exponential_real(&seed, mean));
    return dist_pack(seed, v);
}

extern "C" uint64_t rt_dist_poisson(int32_t seed, int32_t mean) {
    if (mean <= 0) {
        return dist_pack(seed, 0);
    }
    const int32_t v = dist_poisson_int(&seed, mean);
    return dist_pack(seed, v);
}

extern "C" uint64_t rt_dist_chi_square(int32_t seed, int32_t df) {
    if (df <= 0) {
        return dist_pack(seed, 0);
    }
    const int32_t v = dist_round(dist_chi_square_real(&seed, df));
    return dist_pack(seed, v);
}

extern "C" uint64_t rt_dist_t(int32_t seed, int32_t df) {
    if (df <= 0) {
        return dist_pack(seed, 0);
    }
    const int32_t v = dist_round(dist_t_real(&seed, df));
    return dist_pack(seed, v);
}

extern "C" uint64_t rt_dist_erlang(int32_t seed, int32_t k, int32_t mean) {
    if (k <= 0) {
        return dist_pack(seed, 0);
    }
    const int32_t v = dist_round(dist_erlang_real(&seed, k, mean));
    return dist_pack(seed, v);
}

// -- $urandom seeding (LRM §18.13) --------------------------------------------
//
// splitmix64 expansion of a 64-bit selector into the 256-bit xoshiro256++ state,
// the seeding scheme recommended by the xoshiro authors. Called once per process
// (selector = process index) and on $urandom(seed) reseed (selector = user seed).
extern "C" void rt_urandom_seed(uint64_t* state, uint64_t seed) {
    uint64_t x = seed;
    for (int i = 0; i < 4; ++i) {
        uint64_t z = (x += 0x9e3779b97f4a7c15ull);
        z          = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z          = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        state[i]   = z ^ (z >> 31);
    }
}

// -- randc cyclic randomization (LRM 18.4.2) -----------------------------------
//
// The next ordinal of the cycle that `state` keeps (RandcOrder.h), of `last + 1`
// values, which no constraint limits. `rng` seeds a cycle that starts.
extern "C" uint32_t rt_randc_next(uint64_t* state, uint32_t last, uint64_t* rng) {
    static_assert(sizeof(RandcState) == 6 * sizeof(uint64_t));
    auto* const    cycle = reinterpret_cast<RandcState*>(state);
    const uint64_t n     = uint64_t{ last } + 1;
    // A cycle of other values, which constraints left, ends here.
    if (cycle->permitted != 0) {
        *cycle = RandcState{};
    }
    if (n > 256) {
        if (cycle->used[0] >= n) {
            cycle->used[0] = 0;
        }
        if (cycle->used[0] == 0) {
            cycle->seed = xoshiro_next(rng);
        }
        return static_cast<uint32_t>(randc_permute(cycle->seed, n, cycle->used[0]++));
    }
    uint64_t taken = 0;
    for (const uint64_t word : cycle->used) {
        taken += static_cast<uint64_t>(std::popcount(word));
    }
    if (taken >= n) {
        std::ranges::fill(cycle->used, 0);
        taken = 0;
    }
    if (taken == 0) {
        cycle->seed = xoshiro_next(rng);
    }
    uint32_t next  = 0;
    uint64_t least = 0;
    bool     found = false;
    for (uint32_t k = 0; k < n; ++k) {
        if ((cycle->used[k / 64] >> (k % 64) & 1) != 0) {
            continue;
        }
        if (const uint64_t key = randc_key(cycle->seed, k); !found || key < least) {
            next  = k;
            least = key;
            found = true;
        }
    }
    cycle->used[next / 64] |= 1ULL << (next % 64);
    return next;
}
