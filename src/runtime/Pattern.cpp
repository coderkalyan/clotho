// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// `%p` (LRM 21.2.1.6): a value as an assignment pattern, from its storage and an
// rt_print_type that describes it. An unpacked value is traversed until a singular one,
// wherever it is, so every type prints the same at every depth.

#include "Element.h"
#include "Gc.h"
#include "RuntimeInternal.h"
#include "Scalar.h"
#include "Sequence.h"

#include <cassert>
#include <cstdio>
#include <string_view>
#include <vector>

using namespace rt_internal;

namespace rt_internal {

// A string literal (LRM 5.9) that holds these characters: a quotation mark, a backslash and
// the control characters, "nonprinting" ones, are written as the escapes of Table 5-1.
void append_quoted(std::string& out, const char* p, uint64_t n) {
    out += '"';
    for (uint64_t i = 0; i < n; ++i) {
        const auto c = static_cast<unsigned char>(p[i]);
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\t':
                out += "\\t";
                break;
            case '\v':
                out += "\\v";
                break;
            case '\f':
                out += "\\f";
                break;
            case '\a':
                out += "\\a";
                break;
            default:
                if (c < 0x20 || c == 0x7f) {
                    // Three octal digits, so that a digit that follows is not read as one.
                    out += '\\';
                    out += static_cast<char>('0' + (c >> 6));
                    out += static_cast<char>('0' + ((c >> 3) & 7));
                    out += static_cast<char>('0' + (c & 7));
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    out += '"';
}

} // namespace rt_internal

namespace {

// The planes of a packed value, as rt_arg holds them: 1 bits, x or z bits and z bits. A value
// of one word is kept in place, since printing an element allocates nothing else.
class Packed {
public:
    explicit Packed(uint32_t width)
      : words_(plane_words(width)) {
        if (words_ > 1) {
            many_.assign(size_t{ 3 } * words_, 0);
        }
    }
    uint32_t words() const {
        return words_;
    }
    // Plane 0, 1 or 2.
    uint64_t* plane(uint32_t p) {
        return (words_ == 1 ? one_ : many_.data()) + size_t{ p } * words_;
    }
    const uint64_t* plane(uint32_t p) const {
        return const_cast<Packed*>(this)->plane(p);
    }

private:
    uint32_t              words_;
    uint64_t              one_[3] = {};
    std::vector<uint64_t> many_;
};

// The `width` bits of `v` from bit `lsb`.
Packed slice(const Packed& v, uint64_t lsb, uint32_t width) {
    Packed out(width);
    for (uint32_t p = 0; p < 3; ++p) {
        const uint64_t* from  = v.plane(p);
        uint64_t*       plane = out.plane(p);
        for (uint32_t at = 0; at < width; at += 64) {
            const uint64_t bit   = lsb + at;
            const uint32_t shift = bit % 64;
            uint64_t       word  = from[bit / 64] >> shift;
            if (shift != 0 && bit / 64 + 1 < v.words()) {
                word |= from[bit / 64 + 1] << (64 - shift);
            }
            plane[at / 64] = width - at >= 64 ? word : word & ((uint64_t{ 1 } << (width - at)) - 1);
        }
    }
    return out;
}

Packed load(const uint8_t* slot, const rt_print_type& t) {
    Packed          v(t.width);
    const rt_scalar s{ 0, rt_scalar_integral, t.width, t.is_signed, t.four_state, t.z_off };
    for (uint32_t at = 0; at < t.width; at += 64) {
        const uint32_t   bits = t.width - at < 64 ? t.width - at : 64;
        const ScalarWord word = scalar_word(slot, s, at);
        v.plane(0)[at / 64]   = word.value & ~word.unknown;
        v.plane(1)[at / 64]   = word.unknown;
        if (t.z_off != 0) {
            v.plane(2)[at / 64] = load_slot_bits(slot + t.z_off, t.width, at, bits);
        }
    }
    return v;
}

void print_decimal(std::string& out, const Packed& v, uint32_t width, bool is_signed) {
    clotho::FormatSpec spec{};
    spec.ok        = true;
    spec.conv      = 'd';
    spec.has_width = true; // width 0 => minimal digits (the %0d form)
    const rt_arg a{ width, is_signed ? 1u : 0u, v.plane(0), v.plane(1), v.plane(2) };
    render_arg(out, a, spec);
}

// The enumerator of `t` that `v` is, or null. Each holds its value's three planes, in the
// whole bytes of the enum's width, and matches only with the same x and z bits (LRM 6.19.5.6).
const rt_print_member* find_enumerator(const Packed& v, const rt_print_type& t) {
    const uint32_t n = (t.width + 7) / 8;
    for (uint64_t i = 0; i < t.count; ++i) {
        const uint8_t* bytes = t.members[i].value;
        if (std::memcmp(v.plane(0), bytes, n) == 0 && std::memcmp(v.plane(1), bytes + n, n) == 0 &&
            std::memcmp(v.plane(2), bytes + size_t{ 2 } * n, n) == 0) {
            return &t.members[i];
        }
    }
    return nullptr;
}

// A value within a packed one, or one that is a whole packed value.
void print_packed(std::string& out, const Packed& v, const rt_print_type& t) {
    switch (t.kind) {
        case rt_print_integral:
            print_decimal(out, v, t.width, t.is_signed != 0);
            return;
        case rt_print_enum:
            if (const rt_print_member* m = find_enumerator(v, t)) {
                out += m->name;
                return;
            }
            // "Otherwise the value shall print according to the base type" (LRM 21.2.1.6).
            print_decimal(out, v, t.width, t.is_signed != 0);
            return;
        case rt_print_packed_struct:
            out += "'{";
            for (uint64_t i = 0; i < t.count; ++i) {
                const rt_print_member& m = t.members[i];
                if (i != 0) {
                    out += ", ";
                }
                out += m.name;
                out += ':';
                print_packed(out, slice(v, m.at, m.type->width), *m.type);
            }
            out += '}';
            return;
        case rt_print_tagged: {
            // The tag is in the high bits; a union of one member has none.
            uint64_t tag = 0, tag_unknown = 0;
            if (t.tag_bits != 0) {
                const Packed bits = slice(v, t.width - t.tag_bits, t.tag_bits);
                tag               = bits.plane(0)[0];
                tag_unknown       = bits.plane(1)[0];
            }
            out += "'{";
            if (tag_unknown != 0 || tag >= t.count) {
                // No member is valid, so the whole value prints as a number, which shows the
                // x digits of a union never assigned (docs/LRM_NOTES.md, note 32).
                print_decimal(out, v, t.width, false);
            } else {
                const rt_print_member& m = t.members[tag];
                out += m.name;
                if (m.type != nullptr) { // a void member has no value
                    out += ':';
                    print_packed(out, slice(v, 0, m.type->width), *m.type);
                }
            }
            out += '}';
            return;
        }
        default:
            assert(false && "a packed value holds packed values");
    }
}

// The pattern of one value. With `exact`, the same traversal writes what the value is, for
// $monitor to compare: two values can print alike (4'b1x00 and 4'b1x01 are both X).
class Printer {
public:
    Printer(std::string& out, bool exact, const rt_alloc_site* site)
      : out_(out)
      , exact_(exact)
      , site_(site) {}

    void value(const uint8_t* slot, const rt_print_type& t) {
        switch (t.kind) {
            case rt_print_struct:
                open();
                for (uint64_t i = 0; i < t.count; ++i) {
                    const rt_print_member& m = t.members[i];
                    separate(i);
                    text(m.name);
                    text(":");
                    value(slot + m.at, *m.type);
                }
                close();
                return;
            case rt_print_array:
                list(Sequence{ const_cast<uint8_t*>(slot), 0, t.count, t.count, t.stride }, *t.elem);
                return;
            case rt_print_dynarr:
                list(sequence_of(reinterpret_cast<const rt_dynarr*>(slot), t.stride), *t.elem);
                return;
            case rt_print_queue:
                list(sequence_of(reinterpret_cast<const rt_queue*>(slot), t.stride), *t.elem);
                return;
            case rt_print_assoc:
                assoc(const_cast<rt_assoc*>(reinterpret_cast<const rt_assoc*>(slot)), t);
                return;
            case rt_print_string: {
                const auto* s = reinterpret_cast<const rt_string*>(slot);
                string(rt_string_data(s), rt_string_len(s));
                return;
            }
            case rt_print_real: {
                const rt_scalar s{ 0, rt_scalar_real, t.width, 1, 0, 0 };
                const double    d = scalar_real(slot, s);
                if (exact_) {
                    raw(&d, sizeof d);
                    return;
                }
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%g", d);
                out_ += buf;
                return;
            }
            case rt_print_handle:
            case rt_print_object: {
                uint64_t word = 0;
                std::memcpy(&word, slot, sizeof word);
                if (exact_) {
                    // A collected object's address may be reused, its identity is not.
                    if (t.kind == rt_print_object) {
                        word = rt_gc_identity(reinterpret_cast<void*>(word));
                    }
                    raw(&word, sizeof word);
                    return;
                }
                handle(word != 0, t);
                return;
            }
            default:
                packed(load(slot, t), t);
        }
    }

private:
    void text(std::string_view s) {
        if (!exact_) {
            out_ += s;
        }
    }
    void open() {
        text("'{");
    }
    void close() {
        text("}");
    }
    void separate(uint64_t i) {
        if (i != 0) {
            text(", ");
        }
    }
    void raw(const void* p, size_t n) {
        out_.append(static_cast<const char*>(p), n);
    }

    // LRM 10.10: the empty array is `{}`; an assignment pattern has at least one element.
    // False where there is nothing to print.
    bool begin_list(uint64_t n) {
        if (exact_) {
            raw(&n, sizeof n);
            return n != 0;
        }
        out_ += n != 0 ? "'{" : "{}";
        return n != 0;
    }

    void list(Sequence elements, const rt_print_type& elem) {
        if (!begin_list(elements.len)) {
            return;
        }
        for (uint64_t i = 0; i < elements.len; ++i) {
            separate(i);
            value(elements.at(i), elem);
        }
        close();
    }

    void string(const char* p, uint64_t n) {
        if (exact_) {
            raw(&n, sizeof n);
            raw(p, n);
            return;
        }
        append_quoted(out_, p, n);
    }

    // "except that a null handle value shall print the word null" (LRM 21.2.1.6). Any other
    // prints the name of what its type refers to.
    void handle(bool set, const rt_print_type& t) {
        out_ += set ? t.handle_name : "null";
    }

    void packed(const Packed& v, const rt_print_type& t) {
        if (exact_) {
            raw(v.plane(0), size_t{ 3 } * v.words() * sizeof(uint64_t));
            return;
        }
        print_packed(out_, v, t);
    }

    // The entries in ascending key order (LRM 7.9).
    void assoc(rt_assoc* h, const rt_print_type& t) {
        const uint64_t n = rt_assoc_num(h);
        if (!begin_list(n)) {
            return;
        }
        for (uint64_t i = 0; i < n; ++i) {
            const AssocEntry e = assoc_entry(h, i);
            separate(i);
            key(e.key, t);
            text(":");
            value(e.slot, *t.elem);
        }
        close();
    }

    // A key from the bytes the map holds it as (docs/design/containers.md).
    void key(std::string_view bytes, const rt_print_type& t) {
        const rt_print_type& k = *t.key;
        if (exact_) {
            const uint64_t n = bytes.size();
            raw(&n, sizeof n);
            raw(bytes.data(), n);
            return;
        }
        if (k.kind == rt_print_string) {
            string(bytes.data(), bytes.size());
            return;
        }
        // Written back to storage, then printed. A slot's alignment is at most that of new.
        std::vector<uint8_t> slot(t.key_ops->stride);
        std::memcpy(slot.data(), t.key_ops->proto, slot.size());
        rt_key_decode(t.key_table,
                      reinterpret_cast<const uint8_t*>(bytes.data()),
                      static_cast<uint32_t>(bytes.size()),
                      slot.data(),
                      site_);
        value(slot.data(), k);
        destroy_element(t.key_ops, slot.data());
    }

    std::string&               out_;
    const bool                 exact_;
    const rt_alloc_site* const site_;
};

// One buffer for every call, which only the simulation thread makes, so that printing in a
// loop does not grow a new one each time.
std::string g_text;

} // namespace

extern "C" void rt_format_p(rt_string*           out,
                            const void*          value,
                            const rt_print_type* type,
                            uint32_t             mode,
                            const rt_alloc_site* site) {
    g_text.clear();
    const auto* slot = static_cast<const uint8_t*>(value);
    if (mode == rt_format_name) {
        const rt_print_member* m    = find_enumerator(load(slot, *type), *type);
        const char*            name = m != nullptr ? m->name : "";
        rt_string_assign_bytes(out, name, std::strlen(name), site);
        return;
    }
    Printer(g_text, mode == rt_format_exact, site).value(slot, *type);
    rt_string_assign_bytes(out, g_text.data(), static_cast<uint64_t>(g_text.size()), site);
}
