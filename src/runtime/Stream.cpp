// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// The bit buffers that streaming concatenations are built in (LRM 11.4.14), for a
// stream whose width is known only when it runs, or too large to build as one value.
//
// The buffers form a stack: rt_stream_begin pushes an empty one and every other
// function works on the top one, so a nested stream is re-ordered on its own and
// then appended to the one below (rt_stream_join). A function of the design that runs
// between a begin and its end leaves the stack as it found it: it cannot suspend, and
// ends every stream it begins.
//
// A stream's bit 0 is its first, the most significant. A buffer keeps bit `p` in bit
// 63 - p%64 of word p/64 of each plane, so appending is a shift of whole words. The
// planes are the three of a 4-state value (x-and-z.md); a 2-state value has
// may == must and no z. A buffer that no x or z bit was put into holds `must` alone, and
// gets the other two planes with the first one.

#include "RuntimeInternal.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>

using namespace rt_internal;

namespace {

constexpr uint32_t planes = 3; // must, may, z

struct BitStream {
    uint64_t* words[planes];
    uint64_t  capacity; // words per plane
    uint64_t  bits;
    bool      four; // `may` and `z` are held; without them they are `must` and zero
    // With a `slice`, what is read is the first `shown` bits with the reversal of `slice`-bit
    // blocks undone; without one it is the contents (rt_stream_view).
    uint64_t shown;
    uint32_t slice;
};

struct Stack {
    BitStream*  streams;
    uint32_t depth;
    uint32_t capacity;
};

// Buffers are kept for reuse, so a stream in a loop stops allocating.
thread_local Stack  stack;
thread_local BitStream spare;

BitStream& top() {
    return stack.streams[stack.depth - 1];
}

uint64_t low_bits(uint32_t n) {
    return n >= 64 ? ~uint64_t{ 0 } : (uint64_t{ 1 } << n) - 1;
}

void reserve(BitStream& s, uint64_t bits, const rt_alloc_site* site) {
    const uint64_t words = (bits + 63) / 64;
    if (words <= s.capacity) {
        return;
    }
    const uint64_t capacity = words > s.capacity * 2 ? words : s.capacity * 2;
    for (uint32_t p = 0; p < planes; ++p) {
        auto* grown = static_cast<uint64_t*>(rt_alloc_checked(capacity * 8, site, rt_diag_now()));
        if (s.bits != 0 && (p == 0 || s.four)) {
            std::memcpy(grown, s.words[p], (s.bits + 63) / 64 * 8);
        }
        std::free(s.words[p]);
        s.words[p] = grown;
    }
    s.capacity = capacity;
}

// Gives a buffer that holds `must` alone its other planes.
void widen(BitStream& s) {
    if (s.four) {
        return;
    }
    const uint64_t used = (s.bits + 63) / 64 * 8;
    if (used != 0) {
        std::memcpy(s.words[1], s.words[0], used);
        std::memset(s.words[2], 0, used);
    }
    s.four = true;
}

// Appends the low `n` bits (1 to 64) of a word to one plane, most significant first.
void append_to_plane(uint64_t* words, uint64_t bits, uint64_t value, uint32_t n) {
    const uint64_t at      = bits / 64;
    const uint32_t off     = static_cast<uint32_t>(bits % 64);
    const uint64_t aligned = value << (64 - n);
    words[at]              = off == 0 ? aligned : words[at] | (aligned >> off);
    if (off + n > 64) {
        words[at + 1] = aligned << (64 - off);
    }
}

// Appends the low `n` bits (1 to 64) of each plane of a value.
void append_word(BitStream& s, uint64_t must, uint64_t may, uint64_t z, uint32_t n) {
    if (!s.four && (((must ^ may) | z) & low_bits(n)) != 0) {
        widen(s);
    }
    append_to_plane(s.words[0], s.bits, must, n);
    if (s.four) {
        append_to_plane(s.words[1], s.bits, may, n);
        append_to_plane(s.words[2], s.bits, z, n);
    }
    s.bits += n;
}

// Appends `count` whole words to one plane, `word(k)` being the k-th in stream order.
template<class Word>
void append_words(uint64_t* words, uint64_t bits, uint64_t count, const Word& word) {
    const uint64_t at  = bits / 64;
    const uint32_t off = static_cast<uint32_t>(bits % 64);
    if (off == 0) {
        for (uint64_t k = 0; k < count; ++k) {
            words[at + k] = word(k);
        }
        return;
    }
    uint64_t carry = words[at];
    for (uint64_t k = 0; k < count; ++k) {
        const uint64_t v = word(k);
        words[at + k]    = carry | (v >> off);
        carry            = v << (64 - off);
    }
    words[at + count] = carry;
}

// The 64 bits of a plane from bit `pos`, all of them in the stream.
uint64_t whole_word(const uint64_t* words, uint64_t pos) {
    const uint64_t at  = pos / 64;
    const uint32_t off = static_cast<uint32_t>(pos % 64);
    return off == 0 ? words[at] : words[at] << off | words[at + 1] >> (64 - off);
}

// The `n` bits (1 to 64) of a plane from bit `pos`, the first of them most significant.
// Bits past the end of the stream are zero.
uint64_t read_word(const BitStream& s, uint32_t p, uint64_t pos, uint32_t n) {
    if (pos >= s.bits || (p == 2 && !s.four)) {
        return 0;
    }
    const uint64_t* const words = s.words[s.four ? p : 0];
    const uint64_t        at    = pos / 64;
    const uint32_t        off   = static_cast<uint32_t>(pos % 64);
    uint64_t              v     = words[at] << off;
    if (off != 0 && at + 1 < (s.bits + 63) / 64) {
        v |= words[at + 1] >> (64 - off);
    }
    return v >> (64 - n);
}

// read_word through the view: with a slice, the blocks are cut from the first bit, so that a
// short one is the last, and their order is reversed (LRM 11.4.14.3).
uint64_t view_word(const BitStream& s, uint32_t p, uint64_t pos, uint32_t n) {
    if (s.slice == 0) {
        return read_word(s, p, pos, n);
    }
    uint64_t v = 0;
    while (n != 0) {
        uint32_t take  = n;
        uint64_t chunk = 0;
        if (pos < s.shown) {
            // Only the first block of the view can be short, so the number of bits left tells the
            // block, and how far into it `pos` is.
            const uint64_t left  = s.shown - pos;
            const uint64_t block = (left - 1) / s.slice;
            const uint64_t end   = (block + 1) * s.slice < s.shown ? (block + 1) * s.slice : s.shown;
            const uint64_t size  = end - block * s.slice;
            const uint64_t rest  = left - block * s.slice;
            take                 = rest < n ? static_cast<uint32_t>(rest) : n;
            chunk                = read_word(s, p, block * s.slice + (size - rest), take);
        }
        v = take == 64 ? chunk : v << take | chunk;
        pos += take;
        n -= take;
    }
    return v;
}

// Appends bits [from, to) of `src` to `dst`, which has room for them.
void append_range(BitStream& dst, const BitStream& src, uint64_t from, uint64_t to) {
    if (src.four) {
        widen(dst);
    }
    const uint64_t whole = (to - from) / 64;
    if (whole != 0) {
        const auto copy = [&](uint64_t* words, const uint64_t* source) {
            append_words(words, dst.bits, whole, [&](uint64_t k) { return whole_word(source, from + k * 64); });
        };
        copy(dst.words[0], src.words[0]);
        if (dst.four) {
            copy(dst.words[1], src.words[src.four ? 1 : 0]);
            if (src.four) {
                copy(dst.words[2], src.words[2]);
            } else {
                append_words(dst.words[2], dst.bits, whole, [](uint64_t) { return uint64_t{ 0 }; });
            }
        }
        dst.bits += whole * 64;
        from += whole * 64;
    }
    if (from != to) {
        const auto n = static_cast<uint32_t>(to - from);
        append_word(dst, read_word(src, 0, from, n), read_word(src, 1, from, n), read_word(src, 2, from, n), n);
    }
}

// Bits [lo, lo + n) of a little-endian packed value, `n` from 1 to 64. Only the bytes that hold
// them are read.
uint64_t value_bits(const uint8_t* value, uint64_t lo, uint32_t n) {
    const auto off = static_cast<uint32_t>(lo % 8);
    if (n == 64) {
        uint64_t v;
        std::memcpy(&v, value + lo / 8, 8);
        return off == 0 ? v : v >> off | uint64_t{ value[lo / 8 + 8] } << (64 - off);
    }
    unsigned __int128 v = 0;
    std::memcpy(&v, value + lo / 8, (off + n + 7) / 8);
    return static_cast<uint64_t>(v >> off) & low_bits(n);
}

// ORs the low `n` bits of `bits` into a little-endian packed value from bit `lo`.
void or_value_bits(uint8_t* value, uint64_t lo, uint32_t n, uint64_t bits) {
    const auto        off = static_cast<uint32_t>(lo % 8);
    unsigned __int128 v   = 0;
    std::memcpy(&v, value + lo / 8, (off + n + 7) / 8);
    v |= static_cast<unsigned __int128>(bits & low_bits(n)) << off;
    std::memcpy(value + lo / 8, &v, (off + n + 7) / 8);
}

// Appends a value of `width` bits, the stream having room for it: `must` from bit 0 of its
// integer, `may` from bit `may_lo` of its own, `z` from bit 0 of its own. A 2-state value passes
// null for `may`, and one that holds no z null for `z`.
void append_value(BitStream&     s,
                  const uint8_t* must,
                  const uint8_t* may,
                  uint64_t       may_lo,
                  const uint8_t* z,
                  uint32_t       width) {
    const auto may_bits = [&](uint32_t lo, uint32_t n) {
        return may != nullptr ? value_bits(may, may_lo + lo, n) : value_bits(must, lo, n);
    };
    const auto z_bits = [&](uint32_t lo, uint32_t n) { return z != nullptr ? value_bits(z, lo, n) : 0; };
    // The first chunk is the most significant one, which holds what is left over of whole words.
    const uint32_t whole = width / 64;
    if (const uint32_t n = width % 64; n != 0) {
        const uint32_t lo = whole * 64;
        append_word(s, value_bits(must, lo, n), may_bits(lo, n), z_bits(lo, n), n);
    }
    if (whole == 0) {
        return;
    }
    if (!s.four && may != nullptr) {
        uint64_t unknown = 0;
        for (uint32_t k = 0; k < whole; ++k) {
            unknown |= (value_bits(must, k * 64, 64) ^ may_bits(k * 64, 64)) | z_bits(k * 64, 64);
        }
        if (unknown != 0) {
            widen(s);
        }
    }
    // Where the k-th word in stream order lies in the value.
    const auto lo = [&](uint64_t k) { return static_cast<uint32_t>(whole - 1 - k) * 64; };
    append_words(s.words[0], s.bits, whole, [&](uint64_t k) { return value_bits(must, lo(k), 64); });
    if (s.four) {
        append_words(s.words[1], s.bits, whole, [&](uint64_t k) { return may_bits(lo(k), 64); });
        append_words(s.words[2], s.bits, whole, [&](uint64_t k) { return z_bits(lo(k), 64); });
    }
    s.bits += uint64_t{ whole } * 64;
}

// How the elements of an array lie in memory (rt_stream_put_array).
struct Elements {
    uint64_t stride;
    uint32_t width;
    uint32_t z_off;
    bool     four_state;
    bool     known = false; // a fill reads `must` alone, for every plane
};

// Appends `count` elements of 8 bits, eight to a word of each plane.
void append_bytes(BitStream& s, const uint8_t* at, uint64_t count, const Elements& e) {
    if (!e.four_state && e.stride == 1) {
        const uint64_t whole = count / 8;
        const auto     word  = [&](uint64_t k) {
            uint64_t v;
            std::memcpy(&v, at + k * 8, 8);
            return __builtin_bswap64(v);
        };
        if (whole != 0) {
            append_words(s.words[0], s.bits, whole, word);
            if (s.four) {
                append_words(s.words[1], s.bits, whole, word);
                append_words(s.words[2], s.bits, whole, [](uint64_t) { return uint64_t{ 0 }; });
            }
            s.bits += whole * 64;
            at += whole * 8;
            count -= whole * 8;
        }
    }
    const uint32_t may_off = e.four_state ? 1 : 0;
    while (count != 0) {
        const uint32_t n             = count < 8 ? static_cast<uint32_t>(count) : 8;
        uint64_t       value[planes] = { 0, 0, 0 };
        for (uint32_t k = 0; k < n; ++k, at += e.stride) {
            value[0] = value[0] << 8 | at[0];
            value[1] = value[1] << 8 | at[may_off];
            value[2] = value[2] << 8 | (e.z_off != 0 ? at[e.z_off] : 0);
        }
        append_word(s, value[0], value[1], value[2], n * 8);
        count -= n;
    }
}

// Whether elements of this width lie one to a byte of each plane and a whole number of them
// make a word.
bool fits_byte(uint32_t width) {
    return width == 1 || width == 2 || width == 4;
}

// Appends `count` elements of 1, 2 or 4 bits, a word of them at a time.
void append_small(BitStream& s, const uint8_t* at, uint64_t count, const Elements& e) {
    const uint32_t per  = 64 / e.width;
    const uint32_t mask = (1U << e.width) - 1;
    while (count != 0) {
        const uint32_t n             = count < per ? static_cast<uint32_t>(count) : per;
        uint64_t       value[planes] = { 0, 0, 0 };
        for (uint32_t k = 0; k < n; ++k, at += e.stride) {
            const uint32_t must = at[0] & mask;
            value[0]            = value[0] << e.width | must;
            value[1]            = value[1] << e.width | (e.four_state ? (at[0] >> e.width) & mask : must);
            value[2]            = value[2] << e.width | (e.z_off != 0 ? at[e.z_off] & mask : 0U);
        }
        append_word(s, value[0], value[1], value[2], n * e.width);
        count -= n;
    }
}

void append_elements(BitStream& s, const uint8_t* at, uint64_t count, const Elements& e) {
    if (e.width == 8) {
        append_bytes(s, at, count, e);
        return;
    }
    if (fits_byte(e.width)) {
        append_small(s, at, count, e);
        return;
    }
    for (; count != 0; --count, at += e.stride) {
        append_value(s, at, e.four_state ? at : nullptr, e.width, e.z_off != 0 ? at + e.z_off : nullptr, e.width);
    }
}

// Appends `count` elements that an array does not have, each the value of a read outside it
// (LRM 7.4.5, Table 7-1): x if 4-state, else 0.
void append_missing(BitStream& s, uint64_t count, const Elements& e) {
    for (uint64_t bits = count * e.width; bits != 0;) {
        const auto n = static_cast<uint32_t>(bits < 64 ? bits : 64);
        append_word(s, 0, e.four_state ? ~uint64_t{ 0 } : 0, 0, n);
        bits -= n;
    }
}

// Writes `count` elements of 8 bits from bit `pos` of the stream, eight to a word of each plane.
void fill_bytes(const BitStream& s, uint64_t pos, uint8_t* at, uint64_t count, const Elements& e) {
    if (!e.four_state && e.stride == 1 && s.slice == 0) {
        for (; count >= 8; count -= 8, at += 8, pos += 64) {
            const uint64_t word = __builtin_bswap64(read_word(s, 0, pos, 64));
            std::memcpy(at, &word, 8);
        }
    }
    while (count != 0) {
        const uint32_t n             = count < 8 ? static_cast<uint32_t>(count) : 8;
        const uint64_t value[planes] = { view_word(s, 0, pos, n * 8),
                                         view_word(s, e.known ? 0 : 1, pos, n * 8),
                                         e.known ? 0 : view_word(s, 2, pos, n * 8) };
        for (uint32_t k = 0; k < n; ++k, at += e.stride) {
            const uint32_t shift = (n - 1 - k) * 8;
            at[0]                = static_cast<uint8_t>(value[0] >> shift);
            if (e.four_state) {
                at[1] = static_cast<uint8_t>(value[1] >> shift);
            }
            if (e.z_off != 0) {
                at[e.z_off] = static_cast<uint8_t>(value[2] >> shift);
            }
        }
        pos += n * 8;
        count -= n;
    }
}

// Writes `count` elements of 1, 2 or 4 bits from bit `pos` of the stream, a word of them at a
// time.
void fill_small(const BitStream& s, uint64_t pos, uint8_t* at, uint64_t count, const Elements& e) {
    const uint32_t per  = 64 / e.width;
    const uint32_t mask = (1U << e.width) - 1;
    while (count != 0) {
        const uint32_t n             = count < per ? static_cast<uint32_t>(count) : per;
        const uint32_t bits          = n * e.width;
        const uint64_t value[planes] = { view_word(s, 0, pos, bits),
                                         e.four_state ? view_word(s, e.known ? 0 : 1, pos, bits) : 0,
                                         e.known || e.z_off == 0 ? 0 : view_word(s, 2, pos, bits) };
        for (uint32_t k = 0; k < n; ++k, at += e.stride) {
            const uint32_t shift = (n - 1 - k) * e.width;
            const auto     must  = static_cast<uint32_t>(value[0] >> shift) & mask;
            const auto     may   = static_cast<uint32_t>(value[1] >> shift) & mask;
            at[0]                = static_cast<uint8_t>(e.four_state ? must | may << e.width : must);
            if (e.z_off != 0) {
                at[e.z_off] = static_cast<uint8_t>((value[2] >> shift) & mask);
            }
        }
        pos += bits;
        count -= n;
    }
}

// Writes the `width` bits of a plane from bit `pos` of the stream to the little-endian value at
// `out`, the padding bits of whose last byte become zero.
void fill_value(const BitStream& s, uint32_t p, uint64_t pos, uint8_t* out, uint32_t width) {
    const uint32_t whole = width / 64;
    const uint32_t top   = width % 64;
    if (top != 0) {
        const uint64_t word = view_word(s, p, pos, top);
        std::memcpy(out + whole * 8, &word, (top + 7) / 8);
        pos += top;
    }
    // The words that lie in the stream as it is held are copied without looking at each.
    uint32_t direct = 0;
    if (s.slice == 0 && pos < s.bits && !(p == 2 && !s.four)) {
        const uint64_t inside = (s.bits - pos) / 64;
        direct                = inside < whole ? static_cast<uint32_t>(inside) : whole;
    }
    const uint64_t* const words = s.words[s.four ? p : 0];
    for (uint32_t k = 0; k < direct; ++k) {
        const uint64_t word = whole_word(words, pos + uint64_t{ k } * 64);
        std::memcpy(out + (whole - 1 - k) * 8, &word, 8);
    }
    for (uint32_t k = direct; k < whole; ++k) {
        const uint64_t word = view_word(s, p, pos + uint64_t{ k } * 64, 64);
        std::memcpy(out + (whole - 1 - k) * 8, &word, 8);
    }
}

// Writes `count` contiguous elements from bit `pos` of the stream on.
void fill_span(const BitStream& s, uint64_t pos, uint8_t* data, uint64_t count, const Elements& e) {
    if (e.width == 8) {
        fill_bytes(s, pos, data, count, e);
        return;
    }
    if (fits_byte(e.width)) {
        fill_small(s, pos, data, count, e);
        return;
    }
    for (; count != 0; --count, data += e.stride) {
        // The padding bits of an element are zero.
        std::memset(data, 0, e.stride);
        if (e.width % 8 == 0) {
            // Every plane starts on a byte.
            fill_value(s, 0, pos, data, e.width);
            if (e.four_state) {
                fill_value(s, e.known ? 0 : 1, pos, data + e.width / 8, e.width);
            }
            if (e.z_off != 0 && !e.known) {
                fill_value(s, 2, pos, data + e.z_off, e.width);
            }
            pos += e.width;
            continue;
        }
        for (uint32_t rest = e.width; rest != 0;) {
            const uint32_t n  = rest % 64 != 0 ? rest % 64 : 64;
            const uint32_t lo = rest - n;
            or_value_bits(data, lo, n, view_word(s, 0, pos, n));
            if (e.four_state) {
                or_value_bits(data, uint64_t{ e.width } + lo, n, view_word(s, e.known ? 0 : 1, pos, n));
            }
            if (e.z_off != 0 && !e.known) {
                or_value_bits(data + e.z_off, lo, n, view_word(s, 2, pos, n));
            }
            pos += n;
            rest = lo;
        }
    }
}

// The positions of an array of `size` elements that a run of `count` from `first` names: those
// before the array, those in it from `from` on, and the rest.
struct Run {
    uint64_t before;
    uint64_t from;
    uint64_t inside;
};

Run run_in(uint64_t size, int64_t first, uint64_t count) {
    Run r{ 0, 0, 0 };
    if (first < 0) {
        r.before = -static_cast<uint64_t>(first) < count ? -static_cast<uint64_t>(first) : count;
    } else {
        r.from = static_cast<uint64_t>(first);
    }
    if (r.from < size) {
        r.inside = count - r.before < size - r.from ? count - r.before : size - r.from;
    }
    return r;
}

// `v` with the order of its `slice`-bit units reversed, `slice` a power of two of at most 64.
uint64_t reverse_units(uint64_t v, uint32_t slice) {
    // The low `size` bits of every 2 * size, for a size of 1, 2, 4 and so on.
    static constexpr uint64_t masks[6] = { 0x5555555555555555, 0x3333333333333333, 0x0f0f0f0f0f0f0f0f,
                                           0x00ff00ff00ff00ff, 0x0000ffff0000ffff, 0x00000000ffffffff };
    uint32_t                  end      = 64;
    if (slice <= 8) {
        v   = __builtin_bswap64(v); // the bytes, then the units in each
        end = 8;
    }
    for (uint32_t size = slice; size < end; size *= 2) {
        const uint64_t mask = masks[__builtin_ctz(size)];
        v                   = ((v >> size) & mask) | ((v & mask) << size);
    }
    return v;
}

// Appends bits [from, to) of `src` to `dst`, which has room for them, in reverse order of their
// `slice`-bit blocks, a word at a time. `slice` is a power of two of at most 64 and divides the
// number of bits.
void append_reversed(BitStream& dst, const BitStream& src, uint64_t from, uint64_t to, uint32_t slice) {
    if (src.four) {
        widen(dst);
    }
    const uint64_t whole = (to - from) / 64;
    if (whole != 0) {
        const auto reverse = [&](uint64_t* words, const uint64_t* source) {
            append_words(words, dst.bits, whole, [&](uint64_t k) {
                return reverse_units(whole_word(source, to - (k + 1) * 64), slice);
            });
        };
        reverse(dst.words[0], src.words[0]);
        if (dst.four) {
            reverse(dst.words[1], src.words[src.four ? 1 : 0]);
            if (src.four) {
                reverse(dst.words[2], src.words[2]);
            } else {
                append_words(dst.words[2], dst.bits, whole, [](uint64_t) { return uint64_t{ 0 }; });
            }
        }
        dst.bits += whole * 64;
        to -= whole * 64;
    }
    if (from != to) {
        const auto n     = static_cast<uint32_t>(to - from);
        const auto value = [&](uint32_t p) { return reverse_units(read_word(src, p, from, n), slice) >> (64 - n); };
        append_word(dst, value(0), value(1), value(2), n);
    }
}

// Whether append_reversed takes `slice`.
bool divides_word(uint32_t slice) {
    return slice <= 64 && (slice & (slice - 1)) == 0;
}

} // namespace

extern "C" void rt_stream_begin(const rt_alloc_site* site) {
    if (stack.depth == stack.capacity) {
        const uint32_t capacity = stack.capacity == 0 ? 4 : stack.capacity * 2;
        auto*          grown =
          static_cast<BitStream*>(rt_alloc_checked(capacity * sizeof(BitStream), site, rt_diag_now()));
        std::memset(grown, 0, capacity * sizeof(BitStream));
        if (stack.capacity != 0) {
            std::memcpy(grown, stack.streams, stack.capacity * sizeof(BitStream));
        }
        std::free(stack.streams);
        stack.streams  = grown;
        stack.capacity = capacity;
    }
    BitStream& pushed = stack.streams[stack.depth++];
    pushed.bits       = 0;
    pushed.shown      = 0;
    pushed.slice      = 0;
    pushed.four       = false;
}

extern "C" void rt_stream_end(void) {
    --stack.depth;
}

extern "C" uint64_t rt_stream_length(void) {
    return top().bits;
}

extern "C" void rt_stream_put_array(const uint8_t*       data,
                                    uint64_t             head,
                                    uint64_t             cap,
                                    uint64_t             size,
                                    int64_t              first,
                                    uint64_t             count,
                                    uint64_t             stride,
                                    uint32_t             width,
                                    uint32_t             z_off,
                                    uint32_t             four_state,
                                    const rt_alloc_site* site) {
    BitStream& s = top();
    reserve(s, s.bits + count * width, site);
    const Elements e{ stride, width, z_off, four_state != 0 };
    const Run      run = run_in(size, first, count);
    append_missing(s, run.before, e);
    if (run.inside != 0) {
        // A ring's elements run from `head` to the end of its buffer, then from the buffer's start.
        const uint64_t at    = head + run.from < cap ? head + run.from : head + run.from - cap;
        const uint64_t front = run.inside < cap - at ? run.inside : cap - at;
        append_elements(s, data + at * stride, front, e);
        if (front != run.inside) {
            append_elements(s, data, run.inside - front, e);
        }
    }
    append_missing(s, count - run.before - run.inside, e);
}

extern "C" void rt_stream_put_string(const rt_string* str, const rt_alloc_site* site) {
    BitStream&     s   = top();
    const uint64_t len = str_len(str);
    reserve(s, s.bits + len * 8, site);
    append_bytes(s, reinterpret_cast<const uint8_t*>(str_data(str)), len, Elements{ 1, 8, 0, false });
}

extern "C" void rt_stream_fill_string(rt_string* dst, uint64_t pos, uint64_t count, const rt_alloc_site* site) {
    const BitStream& s = top();
    char             bytes[256];
    size_t           held = 0;
    for (uint64_t k = 0; k < count; k += 8) {
        const uint32_t n    = count - k < 8 ? static_cast<uint32_t>(count - k) : 8;
        const uint64_t word = view_word(s, 0, pos + k * 8, n * 8);
        if (held + 8 > sizeof(bytes)) {
            rt_string_append_bytes(dst, bytes, held, site);
            held = 0;
        }
        // Eight bytes, none of them zero, go in one copy.
        if (n == 8 && ((word - 0x0101010101010101) & ~word & 0x8080808080808080) == 0) {
            const uint64_t swapped = __builtin_bswap64(word);
            std::memcpy(bytes + held, &swapped, 8);
            held += 8;
            continue;
        }
        for (uint32_t j = n; j-- != 0;) {
            // A zero byte is not part of a string (LRM 6.16).
            if (const auto c = static_cast<char>(word >> (j * 8)); c != 0) {
                bytes[held++] = c;
            }
        }
    }
    rt_string_append_bytes(dst, bytes, held, site);
}

namespace {

// Puts the buffer built in `spare` on top, and keeps the old one's storage as the next spare.
void take_spare() {
    BitStream&      s         = top();
    const BitStream unordered = s;
    s                         = spare;
    spare                     = unordered;
    s.slice                   = 0;
}

} // namespace

// Reverses the order of the stream's `slice`-bit blocks, cut from its last bit, so that a
// short block is its first (LRM 11.4.14.2).
extern "C" void rt_stream_reorder(uint32_t slice, const rt_alloc_site* site) {
    const BitStream& s = top();
    spare.bits         = 0;
    spare.four         = false;
    reserve(spare, s.bits, site);
    if (s.four) {
        widen(spare);
    }
    if (divides_word(slice)) {
        const uint64_t rest = s.bits % slice;
        append_reversed(spare, s, rest, s.bits, slice);
        append_range(spare, s, 0, rest);
    } else {
        for (uint64_t end = s.bits; end != 0;) {
            const uint64_t start = end > slice ? end - slice : 0;
            append_range(spare, s, start, end);
            end = start;
        }
    }
    take_spare();
}

extern "C" void rt_stream_view(uint64_t bits, uint32_t slice) {
    top().shown = bits;
    top().slice = slice;
}

extern "C" void rt_stream_settle(const rt_alloc_site* site) {
    BitStream& s = top();
    if (s.shown < s.bits) {
        s.bits = s.shown;
        // read_word takes the bits of the last word past the end to be zero.
        if (s.bits % 64 != 0) {
            for (uint32_t p = 0; p < (s.four ? planes : 1); ++p) {
                s.words[p][s.bits / 64] &= ~uint64_t{ 0 } << (64 - s.bits % 64);
            }
        }
    }
    if (s.slice != 0) {
        spare.bits = 0;
        spare.four = false;
        reserve(spare, s.bits, site);
        if (s.four) {
            widen(spare);
        }
        if (divides_word(s.slice)) {
            const uint64_t whole = s.bits - s.bits % s.slice;
            append_range(spare, s, whole, s.bits);
            append_reversed(spare, s, 0, whole, s.slice);
        } else {
            for (uint64_t block = (s.bits + s.slice - 1) / s.slice; block-- != 0;) {
                const uint64_t start = block * s.slice;
                append_range(spare, s, start, start + s.slice < s.bits ? start + s.slice : s.bits);
            }
        }
        take_spare();
    }
    top().slice = 0;
    top().shown = top().bits;
}

extern "C" void rt_stream_join(const rt_alloc_site* site) {
    const BitStream& inner = top();
    BitStream&       outer = stack.streams[stack.depth - 2];
    reserve(outer, outer.bits + inner.bits, site);
    append_range(outer, inner, 0, inner.bits);
    --stack.depth;
}

extern "C" void rt_stream_fill(uint64_t pos,
                               uint8_t* data,
                               uint64_t head,
                               uint64_t cap,
                               uint64_t size,
                               int64_t  first,
                               uint64_t count,
                               uint64_t stride,
                               uint32_t width,
                               uint32_t z_off,
                               uint32_t four_state,
                               uint32_t two_state) {
    const BitStream& s = top();
    const Elements   e{ stride, width, z_off, four_state != 0, two_state != 0 };
    const Run        run = run_in(size, first, count);
    if (run.inside == 0) {
        return;
    }
    // The elements before the array take their bits too.
    pos += run.before * width;
    const uint64_t at    = head + run.from < cap ? head + run.from : head + run.from - cap;
    const uint64_t front = run.inside < cap - at ? run.inside : cap - at;
    fill_span(s, pos, data + at * stride, front, e);
    if (front != run.inside) {
        fill_span(s, pos + front * width, data, run.inside - front, e);
    }
}
