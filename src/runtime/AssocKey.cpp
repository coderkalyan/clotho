// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// The bytes of a struct, unpacked-array or container key of an associative array: the
// encoder and the decoder of the format rt_key_field lists (Runtime.h).
//
// Both recurse into a nested field, so their depth is the nesting of the key's type, which
// is finite, and never that of its value.
//
// rt_key_encode is also in the bitcode image (BitcodeImage.cpp), from which the backend
// makes a copy per key table with the table's constants folded in (ir/llvm/RuntimeBitcode.cpp).
// The image has nothing else of this file: a copy calls the runtime for a nested field and
// for a larger buffer.

#include "Gc.h"
#include "Runtime.h"

#include <cassert>
#include <cstdint>
#include <cstring>

#if !defined(CLOTHO_BITCODE_IMAGE)
#include "RuntimeInternal.h"

using namespace rt_internal;
#endif

namespace {

// put_be may store 8 bytes whatever it advances by, so this many beyond the last byte of a
// key are writable.
constexpr uint64_t kSlack = rt_key_buf_slack;

#if defined(CLOTHO_BITCODE_IMAGE)
// A copy for one table knows how many bytes a leaf has, and stores that do not overlap can be
// combined.
constexpr bool kKnownSizes = true;
#else
constexpr bool kKnownSizes = false;
#endif

struct Writer {
    rt_key_buf* buf;
    uint8_t*    at;
    uint64_t    unknown; // nonzero once an x or z bit has been read
};

void reserve(Writer& w, uint64_t bytes) {
    if (static_cast<uint64_t>(w.buf->end - w.at) < bytes) {
        w.at = rt_key_buf_grow(w.buf, w.at, bytes);
    }
}

// The low `bytes` (1 to 8) bytes of `v`, most significant first.
void put_be(Writer& w, uint64_t v, uint32_t bytes) {
    const uint64_t be = __builtin_bswap64(v << (64 - 8 * bytes));
    std::memcpy(w.at, &be, kKnownSizes ? bytes : sizeof be);
    w.at += bytes;
}

template<class T>
T load(const uint8_t* p) {
    T v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

// The places of an integral field whose slot's word is a `Word` of up to 8 bytes. As many
// places as fit in 8 bytes are stored together: the hash reads 4 or 8 bytes at a time, and a
// load that spans several smaller stores has to wait for them.
template<class Word>
void encode_words(Writer& w, const rt_key_field& f, const uint8_t* place) {
    const uint64_t mask     = ~uint64_t{ 0 } >> (64 - f.width);
    const uint64_t flip     = f.is_signed != 0 ? uint64_t{ 1 } << (f.width - 1) : 0;
    const uint32_t bytes    = (f.width + 7) / 8;
    const uint64_t together = 8 / bytes;
    uint64_t       xz       = 0;
    for (uint64_t n = 0; n < f.count;) {
        const uint64_t places = f.count - n < together ? 1 : together;
        uint64_t       group  = 0;
        for (uint64_t k = 0; k < places; ++k, place += f.stride) {
            const uint64_t v = load<Word>(place);
            if (f.four_state != 0) {
                xz |= v ^ v >> f.width;
            }
            group |= ((v & mask) ^ flip) << (8 * bytes * (places - 1 - k));
        }
        put_be(w, group, static_cast<uint32_t>(places) * bytes);
        n += places;
    }
    w.unknown |= xz & mask;
}

// Bits [at, at + bits) of the little-endian integer at `slot`, which is a whole number of
// 8-byte words, for `bits` in 1 to 64.
uint64_t load_bits(const uint8_t* slot, uint32_t at, uint32_t bits) {
    const uint8_t* const p     = slot + at / 64 * 8;
    const uint32_t       shift = at % 64;
    uint64_t             v     = load<uint64_t>(p) >> shift;
    if (shift + bits > 64) {
        v |= load<uint64_t>(p + 8) << (64 - shift);
    }
    return v & (~uint64_t{ 0 } >> (64 - bits));
}

// The places of an integral field of any other width, 64 bits at a time from the top.
void encode_wide(Writer& w, const rt_key_field& f, const uint8_t* place) {
    const uint32_t top = (f.width - 1) / 64;
    for (uint64_t n = 0; n < f.count; ++n, place += f.stride) {
        for (uint32_t k = top + 1; k-- > 0;) {
            const uint32_t bits = k == top ? f.width - 64 * top : 64;
            uint64_t       v    = load_bits(place, 64 * k, bits);
            if (f.four_state != 0) {
                w.unknown |= v ^ load_bits(place, f.width + 64 * k, bits);
            }
            if (k == top && f.is_signed != 0) {
                v ^= uint64_t{ 1 } << (bits - 1);
            }
            put_be(w, v, (bits + 7) / 8);
        }
    }
}

void encode_bits(Writer& w, const rt_key_field& f, const uint8_t* place) {
    switch (f.word) {
        case 1:
            return encode_words<uint8_t>(w, f, place);
        case 2:
            return encode_words<uint16_t>(w, f, place);
        case 4:
            return encode_words<uint32_t>(w, f, place);
        case 8:
            return encode_words<uint64_t>(w, f, place);
        default:
            return encode_wide(w, f, place);
    }
}

void encode_string(Writer& w, const rt_string* s, uint64_t room) {
    const uint64_t len = rt_string_len(s);
    reserve(w, len + room);
    put_be(w, len, 4);
    std::memcpy(w.at, rt_string_data(s), len);
    w.at += len;
}

void encode_nested(Writer& w, const rt_key_field& f, const uint8_t* place, uint64_t room) {
    uint64_t unknown = 0;
    w.at             = rt_key_encode_nested(&f, place, w.buf, w.at, &unknown);
    w.unknown |= unknown;
    reserve(w, room);
}

#if defined(CLOTHO_BITCODE_IMAGE)
[[gnu::noinline]] // the backend inlines it, once per field, with the field known
#endif
void encode_field(Writer& w, const rt_key_field& f, const uint8_t* place, uint64_t room) {
    if (f.kind == rt_key_field_bits) {
        encode_bits(w, f, place);
        return;
    }
    for (uint64_t n = 0; n < f.count; ++n, place += f.stride) {
        if (f.kind == rt_key_field_object) {
            put_be(w, rt_gc_identity(load<void*>(place)), 8);
        } else if (f.kind == rt_key_field_string) {
            encode_string(w, reinterpret_cast<const rt_string*>(place), room);
        } else {
            encode_nested(w, f, place, room);
        }
    }
}

// Needs room for the table's `fixed_bytes` and the slack, at the start and so at every place
// from then on: what makes other bytes reserves them on top.
void encode_fields(Writer& w, const rt_key_table* t, const uint8_t* key) {
#if defined(CLOTHO_BITCODE_IMAGE)
    // A call of encode_field per field is what the backend needs.
#pragma clang loop unroll(full)
#endif
    for (uint64_t i = 0; i < t->nfields; ++i) {
        encode_field(w, t->fields[i], key + t->fields[i].offset, t->fixed_bytes + kSlack);
    }
    assert(w.at + kSlack <= w.buf->end && "a key fits its buffer");
}

} // namespace

// `key` is a value of the design and never the buffer, which lets loads of the one and stores
// to the other be combined.
extern "C" int64_t rt_key_encode(const rt_key_table* t, const void* __restrict key, rt_key_buf* buf) {
    Writer w{ buf, buf->data, 0 };
    encode_fields(w, t, static_cast<const uint8_t*>(key));
    return w.unknown != 0 ? -1 : w.at - buf->data;
}

#if !defined(CLOTHO_BITCODE_IMAGE)

extern "C" uint8_t* rt_key_encode_nested(const rt_key_field* f,
                                         const void*         place,
                                         rt_key_buf*         buf,
                                         uint8_t*            at,
                                         uint64_t*           unknown) {
    Writer     w{ buf, at, 0 };
    const auto count = [&](uint64_t n) {
        reserve(w, 4 + kSlack);
        put_be(w, n, 4);
    };
    const auto element = [&](const void* p) {
        reserve(w, f->inner->fixed_bytes + kSlack);
        encode_fields(w, f->inner, static_cast<const uint8_t*>(p));
    };
    switch (f->kind) {
        case rt_key_field_group:
            element(place);
            break;
        case rt_key_field_dynarr: {
            const auto* h = static_cast<const rt_dynarr*>(place);
            count(h->len);
            for (uint64_t i = 0; i < h->len; ++i) {
                element(static_cast<const uint8_t*>(h->data) + i * f->ops->stride);
            }
            break;
        }
        case rt_key_field_queue: {
            const auto* h = static_cast<const rt_queue*>(place);
            count(h->len);
            for (uint64_t i = 0; i < h->len; ++i) {
                element(static_cast<const uint8_t*>(h->base) + rt_queue_slot(h, i) * f->ops->stride);
            }
            break;
        }
        case rt_key_field_assoc: {
            const auto*    h = static_cast<const rt_assoc*>(place);
            const uint64_t n = rt_assoc_num(const_cast<rt_assoc*>(h));
            count(n);
            for (uint64_t i = 0; i < n; ++i) {
                const AssocEntry e = assoc_entry(h, i);
                count(e.key.size());
                reserve(w, e.key.size());
                std::memcpy(w.at, e.key.data(), e.key.size());
                w.at += e.key.size();
                element(e.slot);
            }
            break;
        }
        default:
            assert(false && "a key field of this kind is not nested");
    }
    *unknown = w.unknown;
    return w.at;
}

extern "C" uint8_t* rt_key_buf_grow(rt_key_buf* buf, uint8_t* at, uint64_t bytes) {
    const auto used = static_cast<uint64_t>(at - buf->data);
    const auto cap  = static_cast<uint64_t>(buf->end - buf->data);
    // The buffer lives as long as the process, so it is not a buffer the design owns and the
    // collector's budget does not count it. It is only replaced by one that was allocated.
    const uint64_t want = std::max<uint64_t>({ 256, 2 * cap, used + bytes });
    auto*          data = static_cast<uint8_t*>(std::realloc(buf->data, want));
    if (data == nullptr) {
        alloc_fatal(nullptr, rt_diag_now(), "out of memory for an associative array key");
    }
    buf->data = data;
    buf->end  = data + want;
    return data + used;
}

namespace {

struct Reader {
    const uint8_t*       at;
    const uint8_t*       end;
    const rt_alloc_site* site;
};

const uint8_t* take(Reader& r, uint64_t bytes) {
    assert(static_cast<uint64_t>(r.end - r.at) >= bytes && "a key ends where its table does");
    const uint8_t* const p = r.at;
    r.at += bytes;
    return p;
}

uint64_t get_be(Reader& r, uint32_t bytes) {
    const uint8_t* const p = take(r, bytes);
    switch (bytes) {
        case 1:
            return *p;
        case 2:
            return __builtin_bswap16(load<uint16_t>(p));
        case 4:
            return __builtin_bswap32(load<uint32_t>(p));
        case 8:
            return __builtin_bswap64(load<uint64_t>(p));
        default: {
            uint64_t v = 0;
            for (uint32_t k = 0; k < bytes; ++k) {
                v = v << 8 | p[k];
            }
            return v;
        }
    }
}

template<class T>
void store(uint8_t* p, T v) {
    std::memcpy(p, &v, sizeof v);
}

// The inverses of encode_words, encode_wide and encode_bits. The value has no x or z bit, so
// a 4-state slot gets it twice, and a zero z word.
template<class Word>
void decode_words(Reader& r, const rt_key_field& f, uint8_t* place) {
    const uint64_t flip = f.is_signed != 0 ? uint64_t{ 1 } << (f.width - 1) : 0;
    assert((f.z_off == 0 || f.z_off + sizeof(Word) <= f.stride) && "a z word has its word's room in the slot");
    for (uint64_t n = 0; n < f.count; ++n, place += f.stride) {
        const uint64_t v = get_be(r, (f.width + 7) / 8) ^ flip;
        store(place, static_cast<Word>(f.four_state != 0 ? v | v << f.width : v));
        if (f.z_off != 0) {
            store(place + f.z_off, Word{ 0 });
        }
    }
}

// ORs `v` into the little-endian integer at `slot`, a whole number of 8-byte words, from bit
// `at` up.
void or_bits(uint8_t* slot, uint32_t at, uint64_t v) {
    uint8_t* const p     = slot + at / 64 * 8;
    const uint32_t shift = at % 64;
    store(p, load<uint64_t>(p) | v << shift);
    if (shift != 0 && v >> (64 - shift) != 0) {
        store(p + 8, load<uint64_t>(p + 8) | v >> (64 - shift));
    }
}

void decode_wide(Reader& r, const rt_key_field& f, uint8_t* place) {
    const uint32_t top = (f.width - 1) / 64;
    for (uint64_t n = 0; n < f.count; ++n, place += f.stride) {
        std::memset(place, 0, f.word);
        if (f.z_off != 0) {
            std::memset(place + f.z_off, 0, (f.width + 7) / 8);
        }
        for (uint32_t k = top + 1; k-- > 0;) {
            const uint32_t bits = k == top ? f.width - 64 * top : 64;
            uint64_t       v    = get_be(r, (bits + 7) / 8);
            if (k == top && f.is_signed != 0) {
                v ^= uint64_t{ 1 } << (bits - 1);
            }
            or_bits(place, 64 * k, v);
            if (f.four_state != 0) {
                or_bits(place, f.width + 64 * k, v);
            }
        }
    }
}

void decode_bits(Reader& r, const rt_key_field& f, uint8_t* place) {
    switch (f.word) {
        case 1:
            return decode_words<uint8_t>(r, f, place);
        case 2:
            return decode_words<uint16_t>(r, f, place);
        case 4:
            return decode_words<uint32_t>(r, f, place);
        case 8:
            return decode_words<uint64_t>(r, f, place);
        default:
            return decode_wide(r, f, place);
    }
}

void decode_fields(Reader& r, const rt_key_table* t, uint8_t* key);

void decode_place(Reader& r, const rt_key_field& f, uint8_t* place) {
    switch (f.kind) {
        case rt_key_field_object: {
            void* const object = rt_gc_identity_object(get_be(r, 8));
            std::memcpy(place, &object, sizeof object);
            return;
        }
        case rt_key_field_string: {
            const uint64_t len = get_be(r, 4);
            rt_string_assign_bytes(
              reinterpret_cast<rt_string*>(place), reinterpret_cast<const char*>(take(r, len)), len, r.site);
            return;
        }
        case rt_key_field_dynarr:
        case rt_key_field_queue: {
            rt_dynarr elems{};
            rt_dynarr_new(&elems, f.ops, static_cast<int64_t>(get_be(r, 4)), r.site);
            for (uint64_t i = 0; i < elems.len; ++i) {
                decode_fields(r, f.inner, static_cast<uint8_t*>(elems.data) + i * f.ops->stride);
            }
            if (f.kind == rt_key_field_dynarr) {
                rt_dynarr_move(reinterpret_cast<rt_dynarr*>(place), &elems, f.ops);
            } else {
                rt_queue_assign_dynarr(reinterpret_cast<rt_queue*>(place), &elems, f.ops, f.bound, r.site);
                rt_dynarr_delete(&elems, f.ops);
            }
            return;
        }
        case rt_key_field_assoc: {
            auto* const h = reinterpret_cast<rt_assoc*>(place);
            rt_assoc_reset(h, f.ops);
            for (uint64_t n = get_be(r, 4); n > 0; --n) {
                const auto     klen = static_cast<uint32_t>(get_be(r, 4));
                const uint8_t* k    = take(r, klen);
                decode_fields(r, f.inner, static_cast<uint8_t*>(rt_assoc_put_ptr(h, f.ops, k, klen, r.site)));
            }
            return;
        }
        case rt_key_field_group:
            decode_fields(r, f.inner, place);
            return;
        default:
            assert(false && "a key field has a known kind");
    }
}

void decode_fields(Reader& r, const rt_key_table* t, uint8_t* key) {
    for (uint64_t i = 0; i < t->nfields; ++i) {
        const rt_key_field& f = t->fields[i];
        uint8_t*            place = key + f.offset;
        if (f.kind == rt_key_field_bits) {
            decode_bits(r, f, place);
            continue;
        }
        for (uint64_t n = 0; n < f.count; ++n, place += f.stride) {
            decode_place(r, f, place);
        }
    }
}

} // namespace

extern "C" void rt_key_decode(const rt_key_table*  t,
                              const uint8_t*       bytes,
                              uint32_t             len,
                              void*                key,
                              const rt_alloc_site* site) {
    Reader r{ bytes, bytes + len, site };
    decode_fields(r, t, static_cast<uint8_t*>(key));
    assert(r.at == r.end && "a key's table reads all of its bytes");
}

#endif // !CLOTHO_BITCODE_IMAGE
