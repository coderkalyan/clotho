// libcrv as clotho links it (cmake/Libcrv.cmake): the example of crv.hpp's users,
// `rand bit [7:0] len; rand bit [1:0] kind; bit [7:0] max_len;` with
// `constraint c { kind == 0 -> len < 4; len <= max_len; }`.

#include <doctest/doctest.h>

#include "runtime/RandcOrder.h"
#include "runtime/Runtime.h"
#include "runtime/RuntimeInternal.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

#include <crv.hpp>

TEST_CASE("libcrv solves constraints and reports that there is no solution") {
    crv::Builder    m;
    const crv::Expr len     = m.variable(8).expr;
    const crv::Expr kind    = m.variable(2).expr;
    const crv::Expr max_len = m.variable(8).expr;
    const crv::BlockId c = m.block();
    m.constraint(c, m.implies(m.equal(kind, m.constant(2, 0)), m.less(len, m.constant(8, 4))));
    m.constraint(c, m.less_equal(len, max_len));
    const crv::Finished finished = m.finish();
    REQUIRE(finished.model.has_value());
    crv::Solver                      solver;
    const std::optional<crv::ModelId> model = solver.add(*finished.model);
    REQUIRE(model.has_value());

    std::uint64_t state  = 1;
    auto          random = [&state] {
        state += 0x9e3779b97f4a7c15u;
        std::uint64_t mixed = (state ^ (state >> 30)) * 0xbf58476d1ce4e5b9u;
        mixed               = (mixed ^ (mixed >> 27)) * 0x94d049bb133111ebu;
        return mixed ^ (mixed >> 31);
    };
    const std::array<std::uint8_t, 1> enabled{ 1 };
    std::array<crv::Value, 3>         values{ crv::random_value, crv::random_value, crv::known(10) };
    // Refers to the arrays, so it follows changes of the values.
    const crv::Part call_part = crv::part(*model, values, enabled);
    for (int call = 0; call < 100; ++call) {
        const crv::SolveResult result = solver.solve({ &call_part, 1 }, random);
        REQUIRE(result.status == crv::Status::Solved);
        CHECK(result.values[0] <= 10);
        CHECK(result.values[2] == 10);
        CHECK((result.values[1] != 0 || result.values[0] < 4));
    }
    values = { crv::known(5), crv::known(0), crv::known(10) };
    CHECK(solver.solve({ &call_part, 1 }, random).status == crv::Status::NoSolution);
}

// A `randc` cycle that no constraint limits runs in the runtime, and a constrained one in
// libcrv, under one definition (runtime/RandcOrder.h): from one state and one generator
// both give the same ordinals and leave the same state.
TEST_CASE("the runtime and libcrv order a randc cycle alike") {
    for (const std::uint64_t count : { std::uint64_t{ 1 }, std::uint64_t{ 3 }, std::uint64_t{ 64 },
                                       std::uint64_t{ 65 }, std::uint64_t{ 256 }, std::uint64_t{ 257 },
                                       std::uint64_t{ 1000 }, std::uint64_t{ 1 } << 32 }) {
        CAPTURE(count);
        std::array<std::uint64_t, 4> rng{};
        std::array<std::uint64_t, 4> other{};
        rt_urandom_seed(rng.data(), count);
        rt_urandom_seed(other.data(), count);
        rt_internal::RandcState state{};
        CrvCycleState           library{};
        const auto              next = [](void* words) {
            return rt_internal::xoshiro_next(static_cast<std::uint64_t*>(words));
        };
        for (std::uint64_t draw = 0; draw < 600; ++draw) {
            CAPTURE(draw);
            if (draw == 300) {
                // Constraints narrowed the cycle meanwhile, so it starts over.
                state.permitted = library.permitted = 7;
            }
            const std::uint32_t mine = rt_randc_next(
              reinterpret_cast<std::uint64_t*>(&state), static_cast<std::uint32_t>(count - 1), rng.data());
            REQUIRE(mine == crv_cycle_next(&library, count, next, other.data()));
            REQUIRE(state.seed == library.seed);
            REQUIRE(state.permitted == library.permitted);
            REQUIRE(std::equal(state.used, state.used + 4, library.used));
            REQUIRE(rng == other);
        }
    }
}
