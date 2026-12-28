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
// then appended to the one below (rt_stream_join). No design code runs between a
// begin and its end, which therefore always pair up.
//
// A stream's bit 0 is its first, the most significant. A buffer keeps bit `p` in bit
// 63 - p%64 of word p/64 of each plane, so appending is a shift of whole words. The
// planes are the three of a 4-state value (x-and-z.md); a 2-state value has
// may == must and no z.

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
        if (s.bits != 0) {
            std::memcpy(grown, s.words[p], (s.bits + 63) / 64 * 8);
        }
        std::free(s.words[p]);
        s.words[p] = grown;
    }
    s.capacity = capacity;
}

// Appends the low `n` bits (1 to 64) of a word to each plane, most significant first.
void append_word(BitStream& s, const uint64_t (&value)[planes], uint32_t n) {
    const uint64_t at  = s.bits / 64;
    const uint32_t off = static_cast<uint32_t>(s.bits % 64);
    for (uint32_t p = 0; p < planes; ++p) {
        const uint64_t aligned = value[p] << (64 - n);
        s.words[p][at]         = off == 0 ? aligned : s.words[p][at] | (aligned >> off);
        if (off + n > 64) {
            s.words[p][at + 1] = aligned << (64 - off);
        }
    }
    s.bits += n;
}

// The `n` bits (1 to 64) of a plane from bit `pos`, the first of them most significant.
// Bits past the end of the stream are zero.
uint64_t read_word(const BitStream& s, uint32_t p, uint64_t pos, uint32_t n) {
    if (pos >= s.bits) {
        return 0;
    }
    const uint64_t at  = pos / 64;
    const uint32_t off = static_cast<uint32_t>(pos % 64);
    uint64_t       v   = s.words[p][at] << off;
    if (off != 0 && at + 1 < (s.bits + 63) / 64) {
        v |= s.words[p][at + 1] >> (64 - off);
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
    for (uint64_t pos = from; pos < to;) {
        const auto     n               = static_cast<uint32_t>(to - pos < 64 ? to - pos : 64);
        const uint64_t value[planes]   = { read_word(src, 0, pos, n), read_word(src, 1, pos, n),
                                           read_word(src, 2, pos, n) };
        append_word(dst, value, n);
        pos += n;
    }
}

// Bits [lo, lo + n) of a little-endian packed value, `n` from 1 to 64. Only the bytes that hold
// them are read.
uint64_t value_bits(const uint8_t* value, uint64_t lo, uint32_t n) {
    const auto        off = static_cast<uint32_t>(lo % 8);
    unsigned __int128 v   = 0;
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
    // The first chunk is the most significant one, which holds what is left over of whole words.
    for (uint32_t rest = width; rest != 0;) {
        const uint32_t n             = rest % 64 != 0 ? rest % 64 : 64;
        const uint32_t lo            = rest - n;
        const uint64_t ones          = value_bits(must, lo, n);
        const uint64_t value[planes] = { ones,
                                         may != nullptr ? value_bits(may, may_lo + lo, n) : ones,
                                         z != nullptr ? value_bits(z, lo, n) : 0 };
        append_word(s, value, n);
        rest = lo;
    }
}

// How the elements of an array lie in memory (rt_stream_put_array).
struct Elements {
    uint64_t stride;
    uint32_t width;
    uint32_t z_off;
    bool     four_state;
};

// Appends `count` elements of 8 bits, eight to a word of each plane.
void append_bytes(BitStream& s, const uint8_t* at, uint64_t count, const Elements& e) {
    if (!e.four_state && e.stride == 1) {
        for (; count >= 8; count -= 8, at += 8) {
            uint64_t word;
            std::memcpy(&word, at, 8);
            word                         = __builtin_bswap64(word);
            const uint64_t value[planes] = { word, word, 0 };
            append_word(s, value, 64);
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
        append_word(s, value, n * 8);
        count -= n;
    }
}

void append_elements(BitStream& s, const uint8_t* at, uint64_t count, const Elements& e) {
    if (e.width == 8) {
        append_bytes(s, at, count, e);
        return;
    }
    for (; count != 0; --count, at += e.stride) {
        append_value(s, at, e.four_state ? at : nullptr, e.width, e.z_off != 0 ? at + e.z_off : nullptr, e.width);
    }
}

// Writes `count` elements of 8 bits from bit `pos` of the stream, eight to a word of each plane.
void fill_bytes(const BitStream& s, uint64_t pos, uint8_t* at, uint64_t count, const Elements& e) {
    if (!e.four_state && e.stride == 1) {
        for (; count >= 8; count -= 8, at += 8, pos += 64) {
            const uint64_t word = __builtin_bswap64(read_word(s, 0, pos, 64));
            std::memcpy(at, &word, 8);
        }
    }
    while (count != 0) {
        const uint32_t n             = count < 8 ? static_cast<uint32_t>(count) : 8;
        const uint64_t value[planes] = { read_word(s, 0, pos, n * 8),
                                         read_word(s, 1, pos, n * 8),
                                         read_word(s, 2, pos, n * 8) };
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

// `v` with the order of its `slice`-bit units reversed, `slice` a power of two of at most 64.
uint64_t reverse_units(uint64_t v, uint32_t slice) {
    // The low `size` bits of every 2 * size, for a size of 1, 2, 4 and so on.
    static constexpr uint64_t masks[6] = { 0x5555555555555555, 0x3333333333333333, 0x0f0f0f0f0f0f0f0f,
                                           0x00ff00ff00ff00ff, 0x0000ffff0000ffff, 0x00000000ffffffff };
    for (uint32_t size = slice; size < 64; size *= 2) {
        const uint64_t mask = masks[__builtin_ctz(size)];
        v                   = ((v >> size) & mask) | ((v & mask) << size);
    }
    return v;
}

// Appends bits [from, to) of `src` to `dst`, which has room for them, in reverse order of their
// `slice`-bit blocks, a word at a time. `slice` is a power of two of at most 64 and divides the
// number of bits.
void append_reversed(BitStream& dst, const BitStream& src, uint64_t from, uint64_t to, uint32_t slice) {
    for (uint64_t end = to; end != from;) {
        const auto n = static_cast<uint32_t>(end - from < 64 ? end - from : 64);
        end -= n;
        uint64_t value[planes];
        for (uint32_t p = 0; p < planes; ++p) {
            value[p] = reverse_units(read_word(src, p, end, n), slice) >> (64 - n);
        }
        append_word(dst, value, n);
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
}

extern "C" void rt_stream_end(void) {
    --stack.depth;
}

extern "C" uint64_t rt_stream_length(void) {
    return top().bits;
}

extern "C" void rt_stream_put(
  const uint8_t* must, const uint8_t* may, const uint8_t* z, uint32_t width, const rt_alloc_site* site) {
    BitStream& s = top();
    reserve(s, s.bits + width, site);
    append_value(s, must, may, 0, z, width);
}

extern "C" void rt_stream_put_array(const uint8_t*       data,
                                    uint64_t             head,
                                    uint64_t             cap,
                                    uint64_t             count,
                                    uint64_t             stride,
                                    uint32_t             width,
                                    uint32_t             z_off,
                                    uint32_t             four_state,
                                    const rt_alloc_site* site) {
    BitStream& s = top();
    reserve(s, s.bits + count * width, site);
    const Elements e{ stride, width, z_off, four_state != 0 };
    // A ring's elements run from `head` to the end of its buffer, then from the buffer's start.
    const uint64_t first = count < cap - head ? count : cap - head;
    if (first != 0) {
        append_elements(s, data + head * stride, first, e);
    }
    if (count != first) {
        append_elements(s, data, count - first, e);
    }
}

extern "C" void rt_stream_put_string(const rt_string* str, const rt_alloc_site* site) {
    BitStream&        s   = top();
    const uint64_t len = str_len(str);
    const char*    at  = str_data(str);
    reserve(s, s.bits + len * 8, site);
    for (uint64_t i = 0; i < len; ++i) {
        const auto     c             = static_cast<uint64_t>(static_cast<uint8_t>(at[i]));
        const uint64_t value[planes] = { c, c, 0 };
        append_word(s, value, 8);
    }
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
    reserve(spare, s.bits, site);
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
            for (uint32_t p = 0; p < planes; ++p) {
                s.words[p][s.bits / 64] &= ~uint64_t{ 0 } << (64 - s.bits % 64);
            }
        }
    }
    if (s.slice != 0) {
        spare.bits = 0;
        reserve(spare, s.bits, site);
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
                               uint64_t count,
                               uint64_t stride,
                               uint32_t width,
                               uint32_t z_off,
                               uint32_t four_state) {
    const BitStream& s = top();
    const Elements   e{ stride, width, z_off, four_state != 0 };
    if (width == 8) {
        fill_bytes(s, pos, data, count, e);
        return;
    }
    for (; count != 0; --count, data += stride) {
        // The padding bits of an element are zero.
        std::memset(data, 0, stride);
        for (uint32_t rest = width; rest != 0;) {
            const uint32_t n  = rest % 64 != 0 ? rest % 64 : 64;
            const uint32_t lo = rest - n;
            or_value_bits(data, lo, n, read_word(s, 0, pos, n));
            if (e.four_state) {
                or_value_bits(data, uint64_t{ width } + lo, n, read_word(s, 1, pos, n));
            }
            if (z_off != 0) {
                or_value_bits(data + z_off, lo, n, read_word(s, 2, pos, n));
            }
            pos += n;
            rest = lo;
        }
    }
}

// Writes the `width` bits of the stream from bit `pos` to three little-endian planes, each
// of `bytes` bytes. Bits past the end are zero (LRM 11.4.14, a stream widened on the right).
extern "C" void rt_stream_get(uint64_t pos, uint32_t width, uint32_t bytes, uint8_t* must, uint8_t* may, uint8_t* z) {
    const BitStream&  s           = top();
    uint8_t* const out[planes] = { must, may, z };
    for (uint32_t p = 0; p < planes; ++p) {
        std::memset(out[p], 0, bytes);
    }
    for (uint32_t rest = width; rest != 0;) {
        const uint32_t n  = rest % 64 != 0 ? rest % 64 : 64;
        const uint32_t lo = rest - n;
        for (uint32_t p = 0; p < planes; ++p) {
            const uint64_t word = view_word(s, p, pos + (width - rest), n);
            std::memcpy(out[p] + lo / 8, &word, (n + 7) / 8);
        }
        rest = lo;
    }
}
