// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Reading a number from text: the characters of $fscanf, $sscanf, $value$plusargs, $readmem and
// the string methods.

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace rt_internal {

// The value of `c` as a digit of `base` (at most 16), or -1.
inline int digit_value(int c, int base) {
    int v = -1;
    if (c >= '0' && c <= '9') {
        v = c - '0';
    } else if (c >= 'a' && c <= 'f') {
        v = c - 'a' + 10;
    } else if (c >= 'A' && c <= 'F') {
        v = c - 'A' + 10;
    }
    return v < base ? v : -1;
}

// a = a * mul + add, in place (high bits drop). `mul`/`add` are small (base and a
// single digit), so each partial product fits __int128. The multi-word analogue
// of the scalar `v = v * 10 + d` decimal accumulation.
inline void wide_mul_add(uint64_t* a, uint32_t words, uint64_t mul, uint64_t add) {
    uint64_t carry = add;
    for (uint32_t k = 0; k < words; ++k) {
        const unsigned __int128 p = static_cast<unsigned __int128>(a[k]) * mul + carry;
        a[k]                      = static_cast<uint64_t>(p);
        carry                     = static_cast<uint64_t>(p >> 64);
    }
}

// Two's-complement negate a `words`-word value in place (~a + 1). For one word
// this is the scalar `-v`; the target-width masking happens at write time.
inline void wide_negate(uint64_t* a, uint32_t words) {
    uint64_t carry = 1;
    for (uint32_t k = 0; k < words; ++k) {
        const uint64_t inv = ~a[k] + carry;
        carry              = (carry != 0 && inv == 0) ? 1 : 0;
        a[k]               = inv;
    }
}

// The planes a number is read into: `words` little-endian words each. A reader that takes no
// x and z digits needs only `must`.
struct NumberPlanes {
    uint64_t* must;
    uint64_t* may;
    uint64_t* z;
    uint32_t  words;
};

// Reads one number, a character at a time. The digits, and `_` after the first of them,
// which has no value, are always part of it; the caller says what else is. Bits above the
// planes are dropped, and overflowed() tells that some of a based number's were set.
class NumberReader {
public:
    enum Accepts : uint8_t {
        kDigits  = 0,
        kSign    = 1, // a leading + or -
        kUnknown = 2, // x and z digits; in decimal, one of them in place of the digits
        // A `_` before the first digit, as in text that is converted (LRM Table 21-7,
        // 6.16.9) and not in source text (5.7.1).
        kLeadingUnderscore = 4,
        // `?` as a z digit (LRM Table 21-7), excluded from $readmem files (21.4).
        kQuestion = 8,
    };

    NumberReader(int base, uint8_t accepts, NumberPlanes planes)
        : planes_(planes), base_(base), bits_(base == 16 ? 4 : base == 8 ? 3 : base == 2 ? 1 : 0), accepts_(accepts) {
        for (uint64_t* plane : { planes.must, planes.may, planes.z }) {
            if (plane != nullptr) {
                std::fill_n(plane, planes.words, 0);
            }
        }
    }

    // A number of the numeric conversion `conv` of $fscanf, $sscanf and $value$plusargs (LRM
    // Table 21-7).
    static NumberReader conversion(char conv, NumberPlanes planes) {
        const int base = conv == 'd' ? 10 : conv == 'o' ? 8 : conv == 'b' ? 2 : 16;
        return { base,
                 static_cast<uint8_t>((base == 10 ? kSign | kUnknown : kUnknown) | kLeadingUnderscore | kQuestion),
                 planes };
    }

    // Read the number that the text [first, last) begins with, and return its end.
    const char* read(const char* first, const char* last) {
        while (first < last && take(*first)) {
            ++first;
        }
        finish();
        return first;
    }

    // Take `c` as the next character of the number. False when it is not part of it.
    [[gnu::always_inline]] bool take(int c) {
        if (at_ == At::End) {
            return false;
        }
        if (const int v = digit_value(c, base_); v >= 0) {
            const auto d = static_cast<uint64_t>(v);
            push(d, d, 0);
            return true;
        }
        if (c == '_') {
            if (at_ != At::Digits && (accepts_ & kLeadingUnderscore) == 0) {
                return false;
            }
            at_ = At::Digits;
            return true;
        }
        if ((c == '+' || c == '-') && at_ == At::Start && (accepts_ & kSign) != 0) {
            negative_ = c == '-';
            at_       = At::Signed;
            return true;
        }
        const bool x = c == 'x' || c == 'X';
        const bool z = c == 'z' || c == 'Z' || (c == '?' && (accepts_ & kQuestion) != 0);
        if ((!x && !z) || (accepts_ & kUnknown) == 0) {
            return false;
        }
        if (bits_ != 0) {
            const uint64_t ones = (uint64_t{ 1 } << bits_) - 1;
            push(0, ones, z ? ones : 0);
            return true;
        }
        // Every bit is unknown (LRM 5.7.1), however wide the target is. The sign is an operator,
        // whose result is x for a z operand too (LRM 11.4.3).
        if (at_ == At::Digits) {
            return false;
        }
        std::fill_n(planes_.may, planes_.words, ~uint64_t{ 0 });
        std::fill_n(planes_.z, planes_.words, z && at_ == At::Start ? ~uint64_t{ 0 } : 0);
        digits_ = 1;
        at_     = At::End;
        return true;
    }

    // The digits taken. Without one there is no number, whatever else was taken.
    uint32_t digits() const { return digits_; }

    // The bits the digits of a based number stand for.
    uint32_t digit_bits() const { return digits_ * bits_; }

    // Whether the planes lost a set bit of a based number's value.
    bool overflowed() const {
        return overflowed_;
    }

    // Whether one more digit could need a bit the planes do not have, or the top bit, which
    // holds the sign of a decimal number. A leading zero counts: it adds to digit_bits().
    bool full() const {
        const uint64_t per_digit = bits_ != 0 ? bits_ : 4;
        return (digits_ + uint64_t{ 1 }) * per_digit >= uint64_t{ planes_.words } * 64;
    }

    // Continue in larger planes, which hold the value read so far.
    void widen(NumberPlanes planes) { planes_ = planes; }

    // Call once after the last character taken, unless read() took them: applies the sign and completes the planes.
    void finish() {
        if (bits_ != 0 || at_ == At::End) {
            return;
        }
        if (negative_) {
            wide_negate(planes_.must, planes_.words);
        }
        if (planes_.may != nullptr) {
            std::copy_n(planes_.must, planes_.words, planes_.may);
        }
    }

private:
    enum class At : uint8_t { Start, Signed, Digits, End };

    [[gnu::always_inline]] void push(uint64_t must, uint64_t may, uint64_t z) {
        at_ = At::Digits;
        ++digits_;
        if (bits_ == 0) {
            if (planes_.words == 1) {
                planes_.must[0] = planes_.must[0] * 10 + must;
            } else {
                wide_mul_add(planes_.must, planes_.words, 10, must);
            }
            return;
        }
        overflowed_ |= planes_.must[planes_.words - 1] >> (64 - bits_) != 0;
        shift_in(planes_.must, must);
        if ((accepts_ & kUnknown) != 0) {
            shift_in(planes_.may, may);
            shift_in(planes_.z, z);
        }
    }

    void shift_in(uint64_t* plane, uint64_t digit) const {
        for (uint32_t k = planes_.words - 1; k > 0; --k) {
            plane[k] = plane[k] << bits_ | plane[k - 1] >> (64 - bits_);
        }
        plane[0] = plane[0] << bits_ | digit;
    }

    NumberPlanes planes_;
    int          base_;
    uint32_t     bits_; // per digit; 0 for decimal
    uint32_t     digits_ = 0;
    uint8_t      accepts_;
    At           at_         = At::Start;
    bool         negative_   = false;
    bool         overflowed_ = false;
};

// Recognizes a real number a character at a time: an optional sign, digits with an optional
// point before, between or after them, and an optional exponent, which has a digit (LRM Table
// 21-7; docs/LRM_NOTES.md, notes 89 and 267). It keeps no text; text_to_real converts it.
class RealReader {
public:
    // Whether a `_` may follow a digit, as in a real constant (LRM 5.7.2).
    explicit RealReader(bool underscores) : underscores_(underscores) {}

    // Take `c` as the next character of the number. False when no number goes on with it.
    bool take(int c) {
        const bool digit = c >= '0' && c <= '9';
        if (digit) {
            at_     = at_ >= At::Exponent ? At::ExponentDigit : at_ >= At::Point ? At::FractionDigit : At::Digit;
            digits_ = true;
        } else if (c == '_' && underscores_ && is_digit(at_)) {
            // It has no value, and what may follow is what may follow the digit.
        } else if ((c == '+' || c == '-') && at_ == At::Start) {
            at_ = At::Sign;
        } else if ((c == '+' || c == '-') && at_ == At::Exponent) {
            at_ = At::ExponentSign;
        } else if (c == '.' && at_ < At::Point) {
            at_ = At::Point;
        } else if ((c == 'e' || c == 'E') && digits_ && at_ < At::Exponent) {
            at_ = At::Exponent;
        } else {
            return false;
        }
        ++taken_;
        if (digits_ && at_ != At::Exponent && at_ != At::ExponentSign) {
            number_ = taken_;
        }
        return true;
    }

    // How many of the characters taken are the longest number they begin with, if they begin with
    // one. It is not all of them when an exponent has no digit.
    std::optional<size_t> number() const { return number_; }

    // Whether the characters taken are a number.
    bool complete() const { return number_ == taken_; }

private:
    enum class At : uint8_t { Start, Sign, Digit, Point, FractionDigit, Exponent, ExponentSign, ExponentDigit };

    static bool is_digit(At at) { return at == At::Digit || at == At::FractionDigit || at == At::ExponentDigit; }

    size_t                taken_ = 0;
    std::optional<size_t> number_;
    At                    at_     = At::Start;
    bool                  digits_ = false;
    bool                  underscores_;
};

} // namespace rt_internal
