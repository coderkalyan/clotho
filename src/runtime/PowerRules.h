// What Table 11-4 says of `**` with a negative exponent, for the runtime, which computes it on
// numbers, and for constraints, which build expressions of the solver's model of it.
#pragma once

namespace clotho {

// base ** a negative exponent: 1 for a base of 1, 1 or -1 by the exponent's parity for a base of
// -1, and 0 for any other. A base of 0 gives x, which the caller sees to. A signed base of one
// bit is both 1 and -1, and is -1. `base_is_minus_one` is false for an unsigned base.
template<typename Bool, typename Value, typename Select>
Value negative_power(Bool base_is_one, Bool base_is_minus_one, Bool exponent_is_odd, Value one, Value minus_one,
                     Value zero, Select&& select) {
    return select(base_is_minus_one, select(exponent_is_odd, minus_one, one), select(base_is_one, one, zero));
}

} // namespace clotho
