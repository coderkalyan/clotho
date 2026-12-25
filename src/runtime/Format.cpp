// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Value formatting for $display, $sformatf and friends.

#include "NumberText.h"
#include "RuntimeInternal.h"

using namespace rt_internal;

namespace rt_internal {

TimeFormat timeformat;

// The decimal digits of `v`, without leading zeros ("0" for zero).
static std::string decimal_digits(unsigned __int128 v) {
    std::string s;
    do {
        s.insert(s.begin(), static_cast<char>('0' + static_cast<int>(v % 10)));
        v /= 10;
    } while (v != 0);
    return s;
}

// Render the time `fs` femtoseconds per the current $timeformat, appending the
// unpadded number + suffix to `out` (LRM §20.4.3). fs = 10^-15 s, so the display
// unit of 10^units s is 10^(units+15) fs: the decimal point moves that many places.
// The number is printed with `precision` fractional digits, rounded half away from
// zero as a real converted to an integer is (LRM 6.12.1). Field justification (to
// $timeformat's min_width or an explicit %t width) is the caller's job. `negative`
// makes the time minus `fs`, written with a leading `-` that counts toward the field
// width, as a negative %d does.
//
// The digits are exact: the femtosecond count is a 128-bit integer and the display
// unit only moves the decimal point, so no count loses low bits.
void render_fs(std::string& out, unsigned __int128 fs, bool negative) {
    const std::string digits = decimal_digits(fs);
    const auto        size   = static_cast<int64_t>(digits.size());
    // Digits before the decimal point: the count shifted left by units + 15 places.
    const int64_t point = size - (static_cast<int64_t>(timeformat.units) + 15);
    std::string   whole;
    std::string   frac;
    if (point <= 0) {
        whole = "0";
        frac  = std::string(static_cast<size_t>(-point), '0') + digits;
    } else if (point >= size) {
        whole = digits + std::string(static_cast<size_t>(point - size), '0');
    } else {
        whole = digits.substr(0, static_cast<size_t>(point));
        frac  = digits.substr(static_cast<size_t>(point));
    }

    const auto prec = static_cast<size_t>(timeformat.precision < 0 ? 0 : timeformat.precision);
    // The first digit past `prec` decides the rounding: 5 or more rounds the magnitude up.
    const bool up = frac.size() > prec && frac[prec] >= '5';
    frac.resize(prec, '0');
    std::string all = whole + frac;
    if (up) {
        size_t k = all.size();
        while (k > 0 && all[k - 1] == '9') {
            all[--k] = '0';
        }
        if (k == 0) {
            all.insert(0, 1, '1');
        } else {
            ++all[k - 1];
        }
    }

    const size_t split = all.size() - prec;
    if (negative && all.find_first_not_of('0') != std::string::npos) {
        out += '-';
    }
    out.append(all, 0, split);
    if (prec > 0) {
        out += '.';
        out.append(all, split, std::string::npos);
    }
    out += timeformat.suffix;
}

// render_fs of a count of design ticks, the integral operand's form.
void render_time(std::string& out, uint64_t ticks, bool negative) {
    render_fs(out, static_cast<unsigned __int128>(ticks) * timeformat.tick_fs, negative);
}

// A real %t operand: `ticks` is its value in design ticks, fraction included, since
// the frontend scales a real without rounding it. The magnitude splits into whole
// ticks and a fraction, whose femtoseconds are cut off, not rounded: render_fs rounds
// by the first digit past those shown, and only then is the time rounded once (LRM
// 20.4.3; docs/LRM_NOTES.md, note 40). If the digits reach the femtosecond, the
// fraction of one decides. A magnitude of 2**63 ticks or more is INT64_MAX ticks,
// as an integral operand's is. A count that rounds to zero prints unsigned.
void render_time_real(std::string& out, double ticks) {
    if (std::isnan(ticks)) {
        ticks = 0.0;
    }
    const bool   negative  = ticks < 0.0;
    const double magnitude = std::fabs(ticks);
    uint64_t     whole     = INT64_MAX;
    double       fraction  = 0.0;
    if (magnitude < 9223372036854775808.0) {
        whole    = static_cast<uint64_t>(magnitude);
        fraction = magnitude - static_cast<double>(whole);
    }
    const auto tick_fs = timeformat.tick_fs;
    // fraction = mantissa / 2**shift exactly, so the product with tick_fs (< 2**50) is exact too.
    int               exponent = 0;
    const auto        mantissa = static_cast<uint64_t>(std::ldexp(std::frexp(fraction, &exponent), 53));
    const int         shift    = 53 - exponent;
    const auto        product  = static_cast<unsigned __int128>(mantissa) * tick_fs;
    unsigned __int128 fs       = static_cast<unsigned __int128>(whole) * tick_fs;
    if (shift < 128) {
        fs += product >> shift;
        const int64_t dropped = static_cast<int64_t>(timeformat.units) + 15 - std::max<int64_t>(timeformat.precision, 0);
        if (dropped <= 0) {
            fs += (product >> (shift - 1)) & 1;
        }
    }
    render_fs(out, fs, negative && fs != 0);
}

// A runtime formatting invariant broke: with a COMPILE-TIME format the frontend
// validates every specifier before it reaches the runtime, so these paths are
// unreachable from lowered code. Abort loudly rather than emit silently-wrong
// output. A format string built at run time is validated by dynfmt_fatal
// instead -- there is nothing broken about a design that writes "%q" into one.
[[noreturn]] void format_fatal(const std::string& what) {
    std::fprintf(stderr, "clotho runtime: %s\n", what.c_str());
    std::abort();
}

// The `bits`-wide bit group of little-endian word array `p` (`words` words) at
// bit offset `off`, read straight through the word boundary. `bits` <= 64.
uint64_t bit_group(const uint64_t* p, uint32_t words, uint32_t off, uint32_t bits) {
    const uint32_t wi = off / 64;
    const uint32_t sh = off % 64;
    uint64_t       g  = p[wi] >> sh;
    if (sh != 0 && wi + 1 < words) {
        g |= p[wi + 1] << (64 - sh);
    }
    const uint64_t m = bits >= 64 ? ~uint64_t{ 0 } : ((uint64_t{ 1 } << bits) - 1);
    return g & m;
}

// Render the plane arrays as ceil(width/bits) digits, most-significant first.
// `bits` is 1 (binary), 3 (octal) or 4 (hex). Unknown digits follow LRM
// §21.2.1.3 casing: lowercase x/z when every in-range bit of the group is x / z,
// uppercase X/Z when only some are (Z only when the group has no x bits). The
// top group clips to the operand width so its "every bit" test ignores
// out-of-range bits. `words` is plane_words(width).
void render_digits(std::string& out, const uint64_t* val, const uint64_t* xz, const uint64_t* z, uint32_t words,
                   uint32_t width, uint32_t bits) {
    if (width == 0) {
        width = 1;
    }
    static constexpr char kHex[]   = "0123456789abcdef";
    const uint32_t        digits   = (width + bits - 1) / bits;
    for (uint32_t d = digits; d-- > 0;) {
        const uint32_t off       = d * bits;
        const uint32_t grp_bits  = std::min(bits, width - off);
        const uint64_t gm        = (uint64_t{ 1 } << grp_bits) - 1;
        const uint64_t dxz       = bit_group(xz, words, off, bits) & gm;
        if (dxz == 0) {
            out += kHex[bit_group(val, words, off, bits) & gm];
            continue;
        }
        const uint64_t dz = bit_group(z, words, off, bits) & gm;
        const uint64_t dx = dxz & ~dz;
        if (dx != 0) {
            out += dx == gm ? 'x' : 'X';
        } else {
            out += dz == gm ? 'z' : 'Z';
        }
    }
}

// Decimal string of the unsigned magnitude in little-endian word array `w`
// (`words` words, zero-extended above the value width so no masking is needed).
// Repeated divmod by 1e9 over 32-bit limbs; "0" for a zero value.
std::string wide_udec(const uint64_t* w, uint32_t words) {
    std::vector<uint32_t> limb(2 * words);
    for (uint32_t i = 0; i < words; ++i) {
        limb[2 * i]     = static_cast<uint32_t>(w[i]);
        limb[2 * i + 1] = static_cast<uint32_t>(w[i] >> 32);
    }
    while (limb.size() > 1 && limb.back() == 0) {
        limb.pop_back();
    }
    std::string s;
    for (;;) {
        bool zero = true;
        for (const uint32_t l : limb) {
            if (l != 0) {
                zero = false;
                break;
            }
        }
        if (zero) {
            break;
        }
        uint64_t rem = 0;
        for (uint32_t i = static_cast<uint32_t>(limb.size()); i-- > 0;) {
            const uint64_t cur = (rem << 32) | limb[i];
            limb[i]            = static_cast<uint32_t>(cur / 1000000000ull);
            rem                = cur % 1000000000ull;
        }
        // Nine LSD-first digits of this chunk; the final (most-significant) chunk
        // is trimmed of leading zeros after the loop.
        for (int k = 0; k < 9; ++k) {
            s += static_cast<char>('0' + rem % 10);
            rem /= 10;
        }
    }
    if (s.empty()) {
        return "0";
    }
    while (s.size() > 1 && s.back() == '0') {
        s.pop_back();
    }
    std::reverse(s.begin(), s.end());
    return s;
}

// Automatic %d field width for a width > 64 operand: the decimal length of the
// widest value it can hold. Unsigned -> 2^width - 1; signed -> the most negative
// value's magnitude 2^(width-1) plus the sign character (LRM §21.2.1.2).
uint32_t wide_dec_maxlen(uint32_t width, bool is_signed) {
    const uint32_t        words = plane_words(width);
    std::vector<uint64_t> ext(words, 0);
    if (is_signed) {
        ext[(width - 1) / 64] = uint64_t{ 1 } << ((width - 1) % 64);
        return 1 + static_cast<uint32_t>(wide_udec(ext.data(), words).size());
    }
    for (uint32_t k = 0; k < words; ++k) {
        ext[k] = ~uint64_t{ 0 };
    }
    ext[words - 1] &= (width % 64 == 0) ? ~uint64_t{ 0 } : ((uint64_t{ 1 } << (width % 64)) - 1);
    return static_cast<uint32_t>(wide_udec(ext.data(), words).size());
}

// Decimal digit count of `v` (1 for 0).
uint32_t dec_digits(uint64_t v) {
    uint32_t n = 1;
    while (v >= 10) {
        v /= 10;
        ++n;
    }
    return n;
}

// The one character %d prints for an operand with an x or z bit, or 0 when every
// bit is known (LRM §21.2.1.3): `x` when every bit is x, `z` when every bit is z,
// an uppercase `X` when some bit is x but not every one is, and `Z` when some bit
// is z and none is x. A %t operand follows the same rule (docs/LRM_NOTES.md, note
// 41), so both read it from here. `topm` clips the top word to the operand width;
// the planes are zero above it.
char unknown_decimal_char(const rt_arg& a, uint32_t words, uint64_t topm) {
    bool any_unknown = false, any_x = false, all_x = true, all_z = true;
    for (uint32_t k = 0; k < words; ++k) {
        const uint64_t full = k + 1 == words ? topm : ~uint64_t{ 0 };
        const uint64_t xzk  = a.xz[k] & full;
        const uint64_t zk   = a.z[k] & full;
        const uint64_t xk   = xzk & ~zk;
        any_unknown |= xzk != 0;
        any_x |= xk != 0;
        all_x &= xk == full;
        all_z &= zk == full;
    }
    if (!any_unknown) {
        return 0;
    }
    if (any_x) {
        return all_x ? 'x' : 'X';
    }
    return all_z ? 'z' : 'Z';
}

// Appends the %s text of the `n` bytes `byte_at` returns, first character first. Leading
// zeros are never printed (LRM 21.2.1.7; iverilog prints a space for each). A later zero
// prints as a space (docs/LRM_NOTES.md, note 33).
template<typename ByteAt>
static void append_s_text(std::string& field, size_t n, ByteAt byte_at) {
    size_t i = 0;
    while (i < n && byte_at(i) == '\0') {
        ++i;
    }
    for (; i < n; ++i) {
        const char c = byte_at(i);
        field += c == '\0' ? ' ' : c;
    }
}

// Render one descriptor under the parsed specifier, appending to `out`.
// Justification follows LRM §21.2.1.2: no explicit width sizes the field to the
// largest possible value (decimal space-padded, other radices zero-padded, %t
// to $timeformat's min width); width 0 is the minimal form; an explicit width
// pads on the left (spaces for d/s/c/t, zeros for h/o/b) and never truncates.
// `-` left-justifies with trailing spaces, an extension (docs/LRM_NOTES.md, note 30).
// `dyn` non-null when the format came from a runtime string, in which case an
// undefined conversion is a design error and not a broken invariant.
void render_arg(std::string& out, const rt_arg& a, const clotho::FormatSpec& spec,
                const rt_fmt_dyn* dyn) {
    const uint32_t w     = a.width ? a.width : 1;
    const uint32_t words = plane_words(w);
    // Top-word mask; every plane is zero-extended above `w`, so only the top
    // word needs clipping for the whole-field x/z collapse and magnitude negate.
    const uint64_t topm = (w % 64 == 0) ? ~uint64_t{ 0 } : ((uint64_t{ 1 } << (w % 64)) - 1);

    std::string field;
    // Field width to justify to; an explicit specifier width overrides the
    // per-conversion default filled in below. Width 0 means minimal.
    uint32_t target   = spec.has_width ? spec.width : 0;
    bool     zero_pad = false;

    switch (spec.conv) {
        case 'd':
        case 'D': {
            // Whole-field x/z collapse (LRM §21.2.1.3): see unknown_decimal_char.
            const char unknown = unknown_decimal_char(a, words, topm);
            if (!spec.has_width) {
                // Automatic size: the widest text a `w`-bit operand can take (a
                // signed operand's most negative value, sign included; LRM
                // §21.2.1.2).
                if (w <= 64) {
                    target = (a.flags & 1u) != 0 ? 1 + dec_digits(uint64_t{ 1 } << (w - 1))
                                                 : dec_digits(width_mask(w));
                } else {
                    target = wide_dec_maxlen(w, (a.flags & 1u) != 0);
                }
            }
            if (unknown != 0) {
                field += unknown;
            } else if (w <= 64) {
                const uint64_t mask = width_mask(w);
                const uint64_t val  = a.val[0] & mask;
                if ((a.flags & 1u) != 0) {
                    const uint64_t sext = (w < 64 && ((val >> (w - 1)) & 1u)) ? (val | ~mask) : val;
                    field               = fmt::to_string(static_cast<int64_t>(sext));
                } else {
                    field = fmt::to_string(val);
                }
            } else if ((a.flags & 1u) != 0 && ((a.val[(w - 1) / 64] >> ((w - 1) % 64)) & 1u) != 0) {
                // Negative signed: print the sign and the two's-complement
                // magnitude (2^w - value), computed in place across the words.
                std::vector<uint64_t> mag(words);
                uint64_t              carry = 1;
                for (uint32_t k = 0; k < words; ++k) {
                    const uint64_t inv = ~a.val[k] + carry;
                    carry              = (carry != 0 && inv == 0) ? 1 : 0;
                    mag[k]             = inv;
                }
                mag[words - 1] &= topm;
                field = "-" + wide_udec(mag.data(), words);
            } else {
                field = wide_udec(a.val, words);
            }
            break;
        }
        case 'h':
        case 'H':
        case 'x':
        case 'X':
        case 'o':
        case 'O':
        case 'b':
        case 'B': {
            const char     lc   = static_cast<char>(spec.conv | 0x20);
            const uint32_t bits = lc == 'h' || lc == 'x' ? 4 : lc == 'o' ? 3 : 1;
            render_digits(field, a.val, a.xz, a.z, words, w, bits);
            if (spec.has_width) {
                // An explicit width replaces the automatic sizing: reduce to the
                // minimal digits, then zero-pad back out to the field width
                // (LRM §21.2.1.2 examples: %3h of 32'h5 is "005"; %0h is "a").
                // NOTE: iverilog deviates here (prints the full natural width);
                // the LRM table is explicit, so LRM wins (docs/LRM_NOTES.md, note 31).
                size_t k = 0;
                while (k + 1 < field.size() && field[k] == '0') {
                    ++k;
                }
                field.erase(0, k);
            }
            zero_pad = true;
            break;
        }
        case 'c':
        case 'C':
            field += static_cast<char>(a.val[0] & 0xff);
            break;
        case 't':
        case 'T': {
            // The frontend scales a %t argument to design ticks (scale_to_ticks), so
            // the low word is the tick count and the descriptor's signedness says
            // whether it is negative. render_time converts it per the current
            // $timeformat, whose min width is the default field width for %t.
            //
            // An operand with an x or z bit is not a time: the whole number is the
            // one character %d prints for it, then the suffix, justified as any
            // other %t (docs/LRM_NOTES.md, note 41). The frontend passes such an
            // operand's classification as the 64-bit word's own planes, and a
            // runtime format passes the operand itself (coerce_dyn_arg).
            if ((a.flags & 4u) != 0) {
                // A real operand is a tick count with its fraction (scale_to_ticks).
                render_time_real(field, std::bit_cast<double>(a.val[0]));
            } else if (const char u = unknown_decimal_char(a, words, topm); u != 0) {
                field += u;
                field += timeformat.suffix;
            } else {
                const bool negative = (a.flags & 1u) != 0 && static_cast<int64_t>(a.val[0]) < 0;
                render_time(field, negative ? uint64_t{ 0 } - a.val[0] : a.val[0], negative);
            }
            if (!spec.has_width && timeformat.min_width > 0) {
                target = static_cast<uint32_t>(timeformat.min_width);
            }
            break;
        }
        case 's':
        case 'S':
            if ((a.flags & 2u) != 0) {
                // A string object: `val` is the rt_string handle pointer itself. It holds
                // no zero byte (LRM 6.16) unless it is the text of an unpacked array of
                // byte, whose trailing zeros fill the rest of the array (LRM 5.9).
                const auto*      s = reinterpret_cast<const rt_string*>(a.val);
                std::string_view text{ str_data(s), str_len(s) };
                text = text.substr(0, text.find_last_not_of('\0') + 1);
                append_s_text(field, text.size(), [text](size_t i) { return text[i]; });
                break;
            }
            // A packed value: ASCII chars most-significant first.
            {
                const size_t n = (w + 7) / 8;
                append_s_text(field, n, [&a, n](size_t i) {
                    const size_t j = n - 1 - i;
                    return static_cast<char>(a.val[j / 8] >> (8 * (j % 8)));
                });
            }
            break;
        case 'e':
        case 'E':
        case 'f':
        case 'F':
        case 'g':
        case 'G': {
            // Real conversion: rebuild the C specifier and let snprintf format
            // the whole field — LRM 21.2 Table 21-2 grants the real specifiers
            // full C formatting (width / precision / justification), so the
            // generic justify pass below sees an already-padded field. `val`
            // carries an IEEE-754 double bit pattern (rt_arg flags bit 2).
            std::string cs = "%";
            if (spec.left_justify) {
                cs += '-';
            }
            if (spec.alt) {
                cs += '#';
            }
            if (spec.zero_pad) {
                cs += '0';
            }
            if (spec.has_width) {
                cs += fmt::to_string(spec.width);
            }
            if (spec.has_prec) {
                cs += '.';
                cs += fmt::to_string(spec.prec);
            }
            cs += spec.conv;
            double v = 0.0;
            std::memcpy(&v, a.val, sizeof v);
            const int n = std::snprintf(nullptr, 0, cs.c_str(), v);
            if (n > 0) {
                field.resize(static_cast<size_t>(n) + 1);
                std::snprintf(field.data(), static_cast<size_t>(n) + 1, cs.c_str(), v);
                field.resize(static_cast<size_t>(n));
            }
            break;
        }
        default:
            if (dyn != nullptr) {
                dynfmt_fatal(dyn, spec_name(spec.conv) + " is not a defined conversion (LRM §21.2.1.1)");
            }
            format_fatal("unsupported conversion reached the formatter");
    }

    if (field.size() >= target) {
        out += field;
        return;
    }
    const size_t fill = target - field.size();
    if (spec.left_justify) {
        out += field;
        out.append(fill, ' ');
    } else {
        out.append(fill, zero_pad ? '0' : ' ');
        out += field;
    }
}

// Unformatted output (LRM §21.2.1.1 %u / %z): the operand's 32-bit words, LSB
// word first, native endian. %u transfers the 2-value projection (x/z bits read
// as zero); %z transfers vpi aval/bval pairs per word (x: a=1 b=1, z: a=0 b=1).
void render_unformatted(std::string& out, const rt_arg& a, bool four_state) {
    const uint32_t w     = a.width ? a.width : 1;
    const uint32_t lanes = (w + 31) / 32;
    // The 32-bit lane `k` of a little-endian plane word array; above-width bits
    // are already zero (the codegen zero-extends every plane).
    const auto lane = [](const uint64_t* p, uint32_t k) {
        return static_cast<uint32_t>(p[k / 2] >> (32 * (k % 2)));
    };
    const auto append_lane = [&out](uint32_t u) { out.append(reinterpret_cast<const char*>(&u), sizeof(u)); };
    for (uint32_t k = 0; k < lanes; ++k) {
        const uint32_t val = lane(a.val, k);
        const uint32_t xz  = lane(a.xz, k);
        const uint32_t z   = lane(a.z, k);
        // %u: 2-value projection (x/z read as 0). %z: vpi aval then bval, where
        // aval is the known-1 and x bits and bval marks every unknown bit.
        append_lane(four_state ? ((val & ~xz) | (xz & ~z)) : (val & ~xz));
        if (four_state) {
            append_lane(xz);
        }
    }
}

// The low `words` words of the finite `v` rounded half away from zero, in two's complement (LRM
// 6.12.1, 10.7). What the backend's lower_ftoi emits for Inst::Tag::FtoI.
void real_to_words(double v, uint64_t* out, uint32_t words) {
    std::fill_n(out, words, 0);
    int            exponent = 0;
    const double   fraction = std::frexp(std::round(std::fabs(v)), &exponent);
    const auto     mantissa = static_cast<uint64_t>(std::ldexp(fraction, 53)); // * 2**(exponent - 53)
    const int      up       = exponent - 53;
    if (up <= 0) {
        out[0] = mantissa >> std::min(-up, 63);
    } else {
        const auto     at    = static_cast<uint32_t>(up) / 64;
        const uint32_t shift = static_cast<uint32_t>(up) % 64;
        if (at < words) {
            out[at] = mantissa << shift;
        }
        if (shift != 0 && at + 1 < words) {
            out[at + 1] = mantissa >> (64 - shift);
        }
    }
    if (v < 0) {
        wide_negate(out, words);
    }
}

// real_to_words for 64 bits, as a signed value. NaN and infinity have no integer value: they
// give 0 and saturate, as in the backend.
int64_t sat_round_i64(double v) {
    if (std::isnan(v)) {
        return 0;
    }
    if (std::isinf(v)) {
        return v < 0 ? INT64_MIN : INT64_MAX;
    }
    uint64_t low = 0;
    real_to_words(v, &low, 1);
    return static_cast<int64_t>(low);
}

// The tick count of an integral %t operand under a RUNTIME format: what
// scale_to_ticks puts in the IR for a constant one. The operand's value times the
// unit multiplier `mul` (at least 1), saturating at +-INT64_MAX ticks instead of
// wrapping, the rule a real operand follows (docs/LRM_NOTES.md, note 40).
//
// The sign is the operand's own, read from its top bit at its own width when it is
// signed. The magnitude is taken across every word, so a wide operand is not cut
// to its low one: -2**100 is far beyond the ceiling, not 0.
int64_t integral_time_ticks(const rt_arg& a, uint64_t mul) {
    assert(mul != 0);
    const uint32_t w        = a.width != 0 ? a.width : 1;
    const uint32_t words    = plane_words(w);
    const uint32_t top      = w - 1;
    const bool     negative = (a.flags & 1u) != 0 && ((a.val[top / 64] >> (top % 64)) & 1u) != 0;

    // The magnitude: the planes as they are, or their two's-complement negation
    // over `w` bits (invert, add one, clip the top word to the width).
    uint64_t low   = 0;
    bool     wide  = false;
    uint64_t carry = 1;
    for (uint32_t k = 0; k < words; ++k) {
        uint64_t word = a.val[k];
        if (negative) {
            word  = ~word + carry;
            carry = carry != 0 && word == 0 ? 1 : 0;
            if (k + 1 == words) {
                word &= width_mask(w - 64 * k);
            }
        }
        if (k == 0) {
            low = word;
        } else if (word != 0) {
            wide = true;
        }
    }
    const uint64_t limit = static_cast<uint64_t>(INT64_MAX) / mul;
    if (wide || low > limit) {
        return negative ? -INT64_MAX : INT64_MAX;
    }
    const auto ticks = static_cast<int64_t>(low * mul);
    return negative ? -ticks : ticks;
}

// The value of the `width`-bit little-endian word array `val` as a T, rounded
// once to nearest even (LRM §6.12.1; the same result as the codegen's integral to
// real conversion), negative if `is_signed` and the top bit is set. A value past
// the range of T is an infinity. Unknown bits read as 0: `val` is the must plane.
template<typename T>
static T words_to_fp(const uint64_t* val, uint32_t width, bool is_signed) {
    constexpr int         digits = std::numeric_limits<T>::digits;
    const uint32_t        words = plane_words(width);
    std::vector<uint64_t> mag(val, val + words);
    const uint32_t        top      = width - 1;
    const bool            negative = is_signed && ((mag[top / 64] >> (top % 64)) & 1u) != 0;
    if (negative) {
        uint64_t carry = 1;
        for (uint32_t k = 0; k < words; ++k) {
            const uint64_t inv = ~mag[k] + carry;
            carry              = (carry != 0 && inv == 0) ? 1 : 0;
            mag[k]             = inv;
        }
        if (width % 64 != 0) {
            mag[words - 1] &= (uint64_t{ 1 } << (width % 64)) - 1;
        }
    }
    const auto bit = [&mag](int64_t i) { return (mag[static_cast<size_t>(i) / 64] >> (i % 64)) & 1u; };
    int64_t    msb = -1;
    for (uint32_t k = words; k-- > 0;) {
        if (mag[k] != 0) {
            msb = int64_t{ k } * 64 + 63 - __builtin_clzll(mag[k]);
            break;
        }
    }
    if (msb < 0) {
        return T{ 0 };
    }
    T r{ 0 };
    if (msb < 64) {
        r = static_cast<T>(mag[0]);
    } else {
        uint64_t m = 0;
        for (int64_t i = msb; i > msb - digits; --i) {
            m = (m << 1) | bit(i);
        }
        const bool guard  = bit(msb - digits) != 0;
        bool       sticky = false;
        for (int64_t i = msb - digits - 1; i >= 0 && !sticky; --i) {
            sticky = bit(i) != 0;
        }
        if (guard && (sticky || (m & 1u) != 0)) {
            ++m;
        }
        r = std::ldexp(static_cast<T>(m), static_cast<int>(msb) - digits + 1);
    }
    return negative ? -r : r;
}

double wide_to_double(const uint64_t* val, uint32_t width, bool is_signed) {
    return words_to_fp<double>(val, width, is_signed);
}

float wide_to_float(const uint64_t* val, uint32_t width, bool is_signed) {
    return words_to_fp<float>(val, width, is_signed);
}

// Reconcile one descriptor with the conversion a RUNTIME format asked for.
//
// With a compile-time format lower/SystemTasks.cpp's build_format has the specifier in hand
// and fixes the mismatch in the IR: it emits ItoF for an integral under %e/%f/%g,
// FtoI for a real under %d/%h/%o/%b, scale_to_ticks for %t, and fails the
// compile for the combinations that have no defined answer. A runtime format
// reaches the renderer with the argument already marshalled, so the same
// reconciliation has to happen here -- and the same combinations have to fail,
// loudly and by name, rather than reinterpret one type's bits as another's.
//
// Returns `a` itself when the descriptor already matches; otherwise a descriptor
// backed by `scratch`.
const rt_arg& coerce_dyn_arg(const rt_arg& a, char conv, CoercedArg& scratch, const rt_fmt_dyn* dyn) {
    const char lc        = static_cast<char>(conv | 0x20);
    const bool real_conv = lc == 'e' || lc == 'f' || lc == 'g';
    const bool int_conv  = lc == 'd' || lc == 'h' || lc == 'x' || lc == 'o' || lc == 'b';
    const bool is_real   = (a.flags & 4u) != 0;
    const bool is_str    = (a.flags & 2u) != 0;

    // A synthesized two-state 64-bit descriptor over `scratch.val`.
    const auto synth = [&scratch](bool is_signed) -> const rt_arg& {
        scratch.arg = rt_arg{ 64, is_signed ? 1u : 0u, &scratch.val, &scratch.zero, &scratch.zero };
        return scratch.arg;
    };

    if (is_str) {
        // %s renders the characters, %p the same in quotes (render_p_scalar).
        // Every other conversion would need the packed reinterpretation of those
        // characters, which build_format refuses at compile time for exactly this
        // reason ("a string argument to $display/$write requires %s").
        // TODO: %d / %h / ... of a string object, on both paths at once.
        if (lc != 's' && lc != 'p') {
            dynfmt_fatal(dyn,
                         spec_name(conv) + " of a string argument is not supported: a string "
                                           "renders under %s, or %p in quotes (LRM §21.2.1.1) [unsupported-construct]");
        }
        return a;
    }

    if (is_real) {
        if (real_conv || lc == 'p') {
            return a; // the real specifiers, and %p which renders a real as %g
        }
        if (lc == 't') {
            // The operand in design ticks, fraction kept: render_time_real rounds it
            // to femtoseconds once. Multiplying by the time multiplier here is the
            // same product scale_to_ticks makes for a constant format.
            const double ticks = std::bit_cast<double>(a.val[0]) * static_cast<double>(dyn->time_mul);
            scratch.val        = std::bit_cast<uint64_t>(ticks);
            scratch.arg        = rt_arg{ 64, 0b101u, &scratch.val, &scratch.zero, &scratch.zero };
            return scratch.arg;
        }
        if (int_conv) {
            // Table 21-1 gives these a common integral operand, reached from a
            // real by LRM §21.2.1.2 -> §6.12.1. Signed 64-bit, so a negative
            // prints as two's complement under %h (build_format's own choice).
            scratch.val = static_cast<uint64_t>(sat_round_i64(std::bit_cast<double>(a.val[0])));
            return synth(/*is_signed=*/true);
        }
        if (lc == 'c') {
            // The rounded integer (LRM §6.12.1), of which %c prints the low 8 bits.
            scratch.val = static_cast<uint64_t>(sat_round_i64(std::bit_cast<double>(a.val[0])));
            return synth(/*is_signed=*/true);
        }
        if (lc == 'u' || lc == 'z') {
            // LRM §21.2.1.1: the 2-value / 4-value binary representation of the
            // data, which for a real is its IEEE 754 bit pattern with no unknown
            // bits: 64 bits, or 32 for a shortreal (the codegen widened it).
            const bool single = (a.flags & 16u) != 0;
            double     d      = std::bit_cast<double>(a.val[0]);
            scratch.val       = single ? std::bit_cast<uint32_t>(static_cast<float>(d)) : a.val[0];
            scratch.arg       = rt_arg{ single ? 32u : 64u, 0u, &scratch.val, &scratch.zero, &scratch.zero };
            return scratch.arg;
        }
        dynfmt_fatal(dyn, spec_name(conv) + " with a real argument is not supported [unsupported-construct]");
    }

    // An integral operand.
    if (real_conv) {
        // LRM §6.12.1 integral -> real, so one representation reaches the
        // formatter. Mirrors build_format's ItoF, which reads the must plane and
        // therefore takes x/z bits as 0.
        if (a.width > 64) {
            // One rounding over the whole operand, as the compile-time path's
            // SIToFP / UIToFP does; accumulating word by word would round at each
            // word boundary.
            scratch.val = std::bit_cast<uint64_t>(wide_to_double(a.val, a.width, (a.flags & 1u) != 0));
            scratch.arg = rt_arg{ 64, 0b101u, &scratch.val, nullptr, nullptr };
            return scratch.arg;
        }
        const uint64_t bits = a.val[0];
        double         d    = 0.0;
        if ((a.flags & 1u) != 0 && a.width < 64 && ((bits >> (a.width - 1)) & 1u) != 0) {
            d = static_cast<double>(static_cast<int64_t>(bits | ~width_mask(a.width)));
        } else if ((a.flags & 1u) != 0 && a.width == 64) {
            d = static_cast<double>(static_cast<int64_t>(bits));
        } else {
            d = static_cast<double>(bits);
        }
        scratch.val = std::bit_cast<uint64_t>(d);
        scratch.arg = rt_arg{ 64, 0b101u, &scratch.val, nullptr, nullptr };
        return scratch.arg;
    }
    if (lc == 't') {
        // An operand with an x or z bit has no tick count (LRM §21.2.1.3 rule,
        // docs/LRM_NOTES.md, note 41): hand the renderer the operand itself, which
        // classifies its planes as it does for %d. scale_to_ticks's constant-format
        // path builds a word that classifies the same way.
        const uint32_t w    = a.width != 0 ? a.width : 1;
        const uint64_t topm = (w % 64 == 0) ? ~uint64_t{ 0 } : ((uint64_t{ 1 } << (w % 64)) - 1);
        if (unknown_decimal_char(a, plane_words(w), topm) != 0) {
            return a;
        }
        // scale_to_ticks's count: the operand's value times the unit multiplier,
        // saturating, signed as the operand is (docs/LRM_NOTES.md, note 40).
        scratch.val = static_cast<uint64_t>(integral_time_ticks(a, dyn->time_mul));
        return synth(/*is_signed=*/true);
    }
    return a;
}

// The `%p` text of a SINGULAR value (LRM §21.2.1.6's closing paragraph: an
// element of an aggregate expression prints "as [it] would [print] unformatted").
// Reachable only from a runtime format: with a compile-time one the frontend
// makes the text itself before the renderer sees it, so there is nothing for the
// specifier switch to do.
//
// A number, a real and a string print as Pattern.cpp prints them under a format known at
// compile time. An enum, a packed struct and a tagged union print as numbers here (#772):
// an rt_arg does not say what its type is.
void render_p_scalar(std::string& out, const rt_arg& a) {
    clotho::FormatSpec spec{};
    spec.ok = true;
    if ((a.flags & 4u) != 0) {
        spec.conv = 'g';
        render_arg(out, a, spec);
        return;
    }
    if ((a.flags & 2u) != 0) {
        const auto* str = reinterpret_cast<const rt_string*>(a.val);
        append_quoted(out, str_data(str), str_len(str));
        return;
    }
    // `%0d`: has_width with width 0 is the LRM §21.2.1.2 minimal form. Leaving
    // has_width false would auto-size the field and pad the number.
    spec.conv      = 'd';
    spec.has_width = true;
    render_arg(out, a, spec);
}

// Format `fmt` with the argument descriptors, appending to `out`. Shared by every
// $write-family task ($display / $write / $fdisplay / $fwrite differ only in the
// destination and the folded-in newline, both handled by the caller; $sformat /
// $swrite in the stored destination).
//
// `dyn` null means the format was known at compile time: the frontend validated
// every specifier, matched every descriptor to its conversion and spliced away
// %m / %l / %p, so a malformed or unsupported one here is an invariant break and
// no reconciliation is needed. Non-null means the format is a runtime string
// (LRM §21.3.3's $sformat / $sformatf exception) and none of that happened, so
// every check is made here against the design instead.
void render(std::string& out, std::string_view fmt, uint32_t argc, const rt_arg* argv, const rt_fmt_dyn* dyn) {
    uint32_t ai      = 0;
    uint32_t missing = 0;
    for (size_t pos = 0; pos < fmt.size();) {
        if (fmt[pos] != '%') {
            out += fmt[pos++];
            continue;
        }
        const clotho::FormatSpec spec = clotho::parse_format_spec(fmt.substr(pos + 1));
        if (!spec.ok) {
            if (dyn != nullptr) {
                dynfmt_fatal(dyn, "a runtime format string ends in an incomplete conversion "
                                  "specification (LRM §21.2.1.1)");
            }
            format_fatal("malformed format specifier reached the formatter");
        }
        pos += 1 + spec.len;
        if (spec.conv == '%') {
            out += '%';
            continue;
        }
        if (dyn != nullptr && (spec.conv == 'm' || spec.conv == 'M' || spec.conv == 'l' ||
                               spec.conv == 'L')) {
            // %m / %l consume no argument and name the INVOKING SCOPE, which only
            // the frontend knows: append_format_literal splices the text in at
            // lower time and the runtime never learns either name.
            //
            // TODO: %m / %l in a runtime format string. The hierarchical name and
            // the library.cell of the call site would have to ride the IR record
            // (two more byte runs on SformatInfo / SformatfInfo) and reach the
            // renderer through rt_fmt_dyn.
            dynfmt_fatal(dyn,
                         spec_name(spec.conv) + " is not supported in a runtime format string: "
                                                "it names the invoking scope, which only the "
                                                "compiler knows [unsupported-construct]");
        }
        if (ai >= argc) {
            if (dyn != nullptr) {
                ++missing;
                continue;
            }
            format_fatal("format specifier without a matching argument");
        }
        const rt_arg& raw = argv[ai++];
        CoercedArg    scratch;
        const rt_arg& a = dyn != nullptr ? coerce_dyn_arg(raw, spec.conv, scratch, dyn) : raw;
        if (spec.conv == 'u' || spec.conv == 'U' || spec.conv == 'z' || spec.conv == 'Z') {
            render_unformatted(out, a, spec.conv == 'z' || spec.conv == 'Z');
            continue;
        }
        if (spec.conv == 'p' || spec.conv == 'P') {
            // Only a runtime format reaches here; see render_p_scalar. An
            // aggregate operand cannot: src/lower/ refuses one outright against a
            // runtime format, because rt_arg has no image of it.
            render_p_scalar(out, a);
            continue;
        }
        if (dyn != nullptr && (spec.conv == 'v' || spec.conv == 'V')) {
            // TODO: %v (per-bit net strength) has no runtime model to read at all
            // -- Clotho resolves drive strengths away at the resolver. Rejected on
            // the compile-time path by check_specifier for the same reason.
            dynfmt_fatal(dyn, "%v (net signal strength) is not supported [unsupported-construct]");
        }
        render_arg(out, a, spec, dyn);
    }
    if (dyn != nullptr && missing != 0) {
        dynfmt_warn(dyn,
                    fmt::format("a runtime format string has {} more conversion {} than arguments (LRM 21.3.3)",
                                missing,
                                missing == 1 ? "specification" : "specifications"));
    } else if (dyn != nullptr && ai < argc) {
        const uint32_t extra = argc - ai;
        dynfmt_warn(dyn,
                    fmt::format("a runtime format string has {} extra {} not consumed by any conversion specification "
                                "(LRM 21.3.3)",
                                extra,
                                extra == 1 ? "argument" : "arguments"));
    }
}

// Preopen the standard streams on first file-I/O use, so a design that never
// touches file I/O pays nothing. mcd_channels[0] doubles as the init flag.
void io_ensure_init() {
    if (mcd_channels[0].file != nullptr) {
        return;
    }
    // LRM 21.3.1: STDOUT and STDERR are pre-opened for append.
    mcd_channels[0] = { .file = stdout, .append = true };
    fd_streams      = { { .file = stdin, .writable = false },
                        { .file = stdout, .readable = false, .append = true },
                        { .file = stderr, .readable = false, .append = true } };
}

// Reconstruct a string from a right-justified packed-ASCII vector: byte 0 is the
// last character and the high bytes are zero padding (the layout $readmem and
// $fopen both receive from the backend).
std::string unpack_ascii(const char* buf, uint32_t len) {
    std::string s;
    uint32_t    hi = len;
    while (hi > 0 && buf[hi - 1] == 0) {
        --hi;
    }
    for (uint32_t k = hi; k-- > 0;) {
        s.push_back(static_cast<char>(buf[k]));
    }
    return s;
}

// Reconstruct a string from a right-justified packed-ASCII vector, dropping
// all NUL bytes (LRM 6.16: converting to string removes "\0").
std::string unpack_string(const char* buf, uint32_t len) {
    std::string s;
    for (uint32_t k = len; k-- > 0;) {
        if (buf[k] != 0) {
            s.push_back(static_cast<char>(buf[k]));
        }
    }
    return s;
}

} // namespace rt_internal
