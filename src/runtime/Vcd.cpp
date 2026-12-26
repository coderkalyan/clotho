// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// VCD dumping: variable registry, change records and the writer thread.

#include "RuntimeInternal.h"

#include <charconv>
#include <deque>
#include <span>

using namespace rt_internal;

namespace {

// -- Value-change dump (VCD, LRM §21.7; design in docs/design/waveforms.md) --
//
// The sim thread is the sole producer: at each settled instant rt_vcd_flush reads
// the planes of the variables the dirty set marked, diffs them against a
// per-variable shadow, and appends backend-neutral records to a buffer. A writer
// thread formats whole buffers into VCD text and owns the file. Storage (var
// table, shadows, record buffers, the 1 MiB output buffer) is allocated once at
// the first $dumpvars. After a crash, rt_vcd_crash_flush has the writer finish
// the dump up to the last step the sim thread completed.

// 64-bit words needed to hold `width` bits.
inline uint32_t vcd_nwords(uint32_t width) {
    return (width + 63) / 64;
}

// One dumped scalar/vector variable: its live plane pointers into design state,
// its VCD identifier, and the last value emitted (shadow) for change suppression.
// Planes are multi-word to support arbitrary width; a value is `nwords` 64-bit
// words per plane (little-endian, low word first).
struct VcdVar {
    const uint8_t* mm = nullptr;   // packed must|may plane (i(2W)), or the iW word when narrow
    const uint8_t* z  = nullptr;   // z plane (iW), or null for a never-z / narrow variable
    uint32_t       width       = 0;
    uint32_t       nwords      = 0;   // words per plane
    uint32_t       mm_bytes    = 0;   // significant bytes of the mm slot field (for the raw diff)
    uint32_t       z_bytes     = 0;   // significant bytes of the z field (0 for never-z / narrow)
    bool           narrow      = false;   // 2-state `{ iW }` slot: mm is a bare iW value word
    // real / shortreal: the value word is an IEEE-754 bit pattern, dumped as
    // `r<decimal>` rather than as bits (LRM §21.7.2.1 vector_value_change).
    bool           is_real     = false;
    // named event (LRM 15.5): no value, only occurrences. `mm` points at the
    // event's 64-bit last-trigger tick, so the ordinary shadow diff detects a
    // trigger, and the emitted change is the bare pulse `1<id>`.
    bool is_event = false;
    // Whether the value is written against the identifier code, without the `b`
    // of a vector: one bit whose name has no range.
    bool scalar = false;
    // The line suffix of a second identifier code, whose values are written in
    // the other of the two formats; empty for none (VcdCodes).
    std::string other_suffix;
    // Shadow of the last dumped *raw* slot: mm_bytes of the mm field, then z_bytes
    // of the z field. The diff is a memcmp of these against the live slot; the
    // planes are assembled (vcd_read_planes) only when they differ.
    std::vector<uint8_t> shadow;
    // VCD identifier code, and the precomputed line suffix: idcode+"\n" for a
    // scalar, " "+idcode+"\n" for a vector (appended after the value in one copy).
    std::string idcode;
    std::string suffix;
};

// The sections of a dump (LRM §21.7.2.3): a keyword, value changes, `$end`.
enum class VcdSection : uint8_t { Vars, Off, On, All };
constexpr std::string_view kVcdSectionKeyword[] = { "$dumpvars\n", "$dumpoff\n", "$dumpon\n", "$dumpall\n" };

// The producer -> sink record stream is a byte buffer of self-describing records,
// so a value of any width travels inline and the sink stays stateless. A record is
// a tag byte followed by:
//   tag 1 (time):        u64 tick
//   tag 0 (change):      u32 idx, u32 nwords, then nwords u64 each of must, may, z
//   tag 2 (section):     u8 VcdSection
//   tag 3 (section end): nothing
// Keeping the planes in the record (not a shadow reference) is what lets the sink
// run on another thread or format an alternate backend (FST, viewer).

// The single global VCD engine (the simulator is single-threaded, one dump per
// run). Reset by rt_vcd_close so the next simulation in the same process starts
// clean.
struct VcdEngine {
    std::FILE*            file    = nullptr;
    char*                 iobuf   = nullptr;   // owned output buffer (rendered VCD bytes)
    size_t                out_len = 0;         // bytes pending in iobuf
    rt_wheel*             wheel   = nullptr;    // cached for the close-time flush
    std::string           path;
    std::string           dumpfile_call;
    std::vector<VcdVar>   vars;
    std::vector<uint8_t>  recbuf;    // producer -> sink record byte stream for pending instants
    std::vector<uint64_t> scratch;   // scan buffer: 3*max_nwords words (must | may | z)
    // Activity-driven dirty set: `epoch[i]` is set by rt_vcd_touch when var i is
    // written this instant, including per-element for an unpacked array. A dense
    // byte array parallel to `vars`, so the flush's per-instant index scan reads
    // one byte per variable and never the fat VcdVar struct.
    std::vector<uint8_t> epoch;
    // Bytes already handed to the FILE. With the pending iobuf they are the file's
    // size, which the writer tests against the $dumplimit cap (vcd_admit).
    uint64_t written = 0;
    uint32_t max_nwords = 1;    // widest variable, in words (sizes scratch / buffers)
    uint32_t next_id    = 0;    // next VCD identifier index (assigned per registration)
    bool     started    = false; // header finished ($enddefinitions written)
    uint64_t start_tick             = 0;     // simulation time of the first $dumpvars
    // The time of the last instant that wrote records: a flush at that time continues it
    // rather than marking it again (the close after the final blocks may be at that time).
    uint64_t last_tick              = ~uint64_t{ 0 };
    bool     late_dumpvars_reported = false;
    // The sections the next flush writes, in order (vcd_queue_section).
    std::array<VcdSection, 4> sections{};
    uint8_t                   nsections = 0;

    static constexpr size_t iobuf_size = 1u << 20;   // 1 MiB
};

VcdEngine g_vcd;

// The state a crash handler shares with the writer (rt_vcd_crash_flush).
std::atomic<bool> vcd_writer_live{ false };
#if !defined(_WIN32)
// The process whose thread the writer is. A forked child inherits the handler and
// the writer's pipe, but no writer.
pid_t vcd_writer_pid = 0;
#endif
std::atomic<bool> vcd_crashed{ false }; // a flush was asked for
std::atomic<bool> vcd_saved{ false };   // ... and the writer finished it
// Counts the writes of the output buffer, so the handler can tell a writer at work
// from a stuck one.
std::atomic<uint32_t> vcd_progress{ 0 };
// The leading bytes of g_vcd.recbuf that end with a completed time step.
std::atomic<size_t> vcd_sealed{ 0 };

// All VCD text is rendered into g_vcd.iobuf and written in bulk. This avoids the
// per-character locked stdio (std::fputc takes the FILE lock on every call), which
// dominated the formatter's cost. The buffer is written by whichever thread is
// appending (the sim thread for the header before the writer spawns, the writer
// thread for the body afterwards) -- never concurrently.
void vcd_flush_out() {
    if (g_vcd.out_len != 0) {
        std::fwrite(g_vcd.iobuf, 1, g_vcd.out_len, g_vcd.file);
        g_vcd.written += g_vcd.out_len;
        g_vcd.out_len = 0;
        vcd_progress.fetch_add(1, std::memory_order_relaxed);
    }
}

inline void vcd_put(char c) {
    if (g_vcd.out_len >= VcdEngine::iobuf_size) {
        vcd_flush_out();
    }
    g_vcd.iobuf[g_vcd.out_len++] = c;
}

inline void vcd_puts(std::string_view s) {
    if (g_vcd.out_len + s.size() > VcdEngine::iobuf_size) {
        vcd_flush_out();
        if (s.size() > VcdEngine::iobuf_size) {   // a single string larger than the buffer
            std::fwrite(s.data(), 1, s.size(), g_vcd.file);
            g_vcd.written += s.size();
            return;
        }
    }
    std::memcpy(g_vcd.iobuf + g_vcd.out_len, s.data(), s.size());
    g_vcd.out_len += s.size();
}

void vcd_put_dec(uint64_t v) {
    char t[20];
    int  n = 0;
    if (v == 0) {
        vcd_put('0');
        return;
    }
    while (v != 0) {
        t[n++] = static_cast<char>('0' + v % 10);
        v /= 10;
    }
    while (n != 0) {
        vcd_put(t[--n]);
    }
}

// The decimal text of `v`, written into `buf`.
std::string_view vcd_dec_text(uint64_t v, char (&buf)[20]) {
    const auto [end, ec] = std::to_chars(buf, buf + sizeof(buf), v);
    return { buf, static_cast<size_t>(end - buf) };
}

// -- $dumplimit (LRM §21.7.1.5) --
//
// The cap and the "cap reached" flag are the only VCD state both threads see: the sim
// thread sets the cap at the $dumplimit call, and the writer, which knows how many bytes
// the text takes, admits each write against the cap and sets the flag when it cuts the dump.
// Both are reset at close.
std::atomic<uint64_t> vcd_limit{ 0 };
std::atomic<bool>     vcd_limit_hit{ false };
// Whether a section keyword has been written whose `$end` is not. A cut closes it, so the
// file stays well formed.
bool vcd_in_section = false;

constexpr std::string_view kVcdCutoffHead = "$comment Dump file limit (";
constexpr std::string_view kVcdCutoffTail = " bytes) reached. $end\n";

// Bytes a cut writes after the last admitted write: the `$end` of an open section, and the
// comment. Every admitted write leaves this many bytes under the cap.
size_t vcd_cutoff_reserve(uint64_t cap) {
    char buf[20];
    return 5 + kVcdCutoffHead.size() + vcd_dec_text(cap, buf).size() + kVcdCutoffTail.size();
}

// Whether `n` more bytes may be written: the file is what is written plus what is pending,
// and the cap is reached when a write would leave no room for the cutoff. Then the dump is
// cut: the open section is closed, the comment is written, and every later write is dropped,
// so the file never exceeds the cap. Returns false for a write that must not happen.
bool vcd_admit(size_t n) {
    if (vcd_limit_hit.load(std::memory_order_acquire)) {
        return false;
    }
    const uint64_t cap = vcd_limit.load(std::memory_order_relaxed);
    if (cap == 0 || g_vcd.written + g_vcd.out_len + n + vcd_cutoff_reserve(cap) <= cap) {
        return true;
    }
    if (vcd_in_section) {
        vcd_puts("$end\n");
        vcd_in_section = false;
    }
    vcd_puts(kVcdCutoffHead);
    vcd_put_dec(cap);
    vcd_puts(kVcdCutoffTail);
    vcd_limit_hit.store(true, std::memory_order_release);
    std::fprintf(stderr, "$dumplimit: dump file limit (%" PRIu64 " bytes) reached; dumping stopped\n", cap);
    return false;
}

// Writes one header line from `parts`, when the cap admits all of it.
void vcd_header(std::initializer_list<std::string_view> parts) {
    size_t n = 0;
    for (const std::string_view p : parts) {
        n += p.size();
    }
    if (!vcd_admit(n)) {
        return;
    }
    for (const std::string_view p : parts) {
        vcd_puts(p);
    }
}

// Bytes of a second identifier code's value change (VcdCodes), which vcd_emit writes after the
// first one's.
size_t vcd_other_len(const VcdVar& v) {
    return v.other_suffix.empty() ? 0 : (v.scalar ? 2 : 1) + v.other_suffix.size();
}

// Dense VCD identifier from a variable index: base-94 over the printable range
// 33..126. Uniqueness is all VCD requires; the exact spelling is unspecified.
std::string vcd_idcode(uint32_t n) {
    std::string s;
    do {
        s.push_back(static_cast<char>(33 + n % 94));
        n = n / 94;
    } while (n-- != 0);
    return s;
}

// Decompose femtoseconds-per-tick into a VCD `<magnitude><unit>` timescale. The
// design precision is a power of ten, so the magnitude lands on 1 / 10 / 100.
void vcd_write_timescale(uint64_t tick_fs) {
    struct Unit {
        uint64_t    fs;
        const char* suffix;
    };
    static constexpr Unit units[] = { { 1000000000000000ull, "s" }, { 1000000000000ull, "ms" },
                                      { 1000000000ull, "us" },       { 1000000ull, "ns" },
                                      { 1000ull, "ps" },             { 1ull, "fs" } };
    if (tick_fs == 0) {
        tick_fs = 1;
    }
    uint64_t    magnitude = tick_fs;
    const char* suffix    = "fs";
    for (const Unit& u : units) {
        if (tick_fs % u.fs == 0) {
            magnitude = tick_fs / u.fs;
            suffix    = u.suffix;
            break;
        }
    }
    char digits[20];
    vcd_header({ "$timescale\n\t", vcd_dec_text(magnitude, digits), suffix, "\n$end\n" });
}

// Mask keeping the significant bits of a plane's top word (all bits when the width
// is a multiple of 64).
inline uint64_t vcd_topmask(uint32_t width) {
    const uint32_t r = width % 64;
    return r == 0 ? ~0ull : ((1ull << r) - 1);
}

// dst[0..dstw) = (src[0..srcw) as a bignum) >> shift. Words are little-endian.
void vcd_shr(const uint64_t* src, uint32_t srcw, uint32_t shift, uint64_t* dst, uint32_t dstw) {
    const uint32_t ws = shift / 64;
    const uint32_t bs = shift % 64;
    for (uint32_t k = 0; k < dstw; ++k) {
        const uint64_t lo  = ws + k < srcw ? src[ws + k] : 0;
        uint64_t       val = lo >> bs;
        if (bs != 0) {
            const uint64_t hi = ws + k + 1 < srcw ? src[ws + k + 1] : 0;
            val |= hi << (64 - bs);
        }
        dst[k] = val;
    }
}

// Read a variable's live planes into `out`, laid out must | may | z, each
// `v.nwords` little-endian 64-bit words. The must|may plane is the packed i(2W)
// slot field (bits [0,W) must, [W,2W) may); a narrow slot is a bare iW value.
void vcd_read_planes(const VcdVar& v, uint64_t* out) {
    if (v.nwords == 1) {
        // Fast path for the common width <= 64: three word stores, no memset / no
        // bignum shift. The 2W-bit slot is <= 128 bits, read once via __int128.
        const uint64_t tm = vcd_topmask(v.width);
        if (v.narrow) {
            uint64_t val = 0;
            std::memcpy(&val, v.mm, (v.width + 7) / 8);
            val    = val & tm;
            out[0] = val;   // must
            out[1] = val;   // may == must
            out[2] = 0;     // z
            return;
        }
        unsigned __int128 mm = 0;
        std::memcpy(&mm, v.mm, (2 * v.width + 7) / 8);
        out[0] = static_cast<uint64_t>(mm) & tm;             // must (low W)
        out[1] = static_cast<uint64_t>(mm >> v.width) & tm;  // may  (bits [W,2W))
        uint64_t zz = 0;
        if (v.z != nullptr) {
            std::memcpy(&zz, v.z, (v.width + 7) / 8);
            zz &= tm;
        }
        out[2] = zz;
        return;
    }
    const uint32_t w    = v.width;
    const uint32_t nw   = v.nwords;
    uint64_t*      must = out;
    uint64_t*      may  = out + nw;
    uint64_t*      z    = out + 2 * nw;
    const uint64_t tm   = vcd_topmask(w);
    std::memset(out, 0, static_cast<size_t>(3) * nw * 8);
    if (v.narrow) {
        // A 2-state `{ iW }` slot: the single value word is fully known (may==must).
        std::memcpy(must, v.mm, (w + 7) / 8);
        must[nw - 1] &= tm;
        std::memcpy(may, must, static_cast<size_t>(nw) * 8);
        return;   // z stays 0
    }
    // Copy the 2W-bit must|may field into a zeroed scratch, then split it: must is
    // the low W bits, may is the field shifted right by W.
    const uint32_t rw  = vcd_nwords(2 * w);
    uint64_t*      raw = g_vcd.scratch.data() + 3 * g_vcd.max_nwords;   // scratch tail, reserved
    std::memset(raw, 0, static_cast<size_t>(rw) * 8);
    std::memcpy(raw, v.mm, (2 * w + 7) / 8);
    std::memcpy(must, raw, static_cast<size_t>(nw) * 8);
    must[nw - 1] &= tm;
    vcd_shr(raw, rw, w, may, nw);
    may[nw - 1] &= tm;
    if (v.z != nullptr) {
        std::memcpy(z, v.z, (w + 7) / 8);
        z[nw - 1] &= tm;
    }
}

// Emit a real's value change: `r<decimal> <id>` (LRM §21.7.2.1). The slot holds
// the IEEE-754 bit pattern in its value word -- 64 bits for `real`, 32 for
// `shortreal`, which widens to double so the file carries one representation.
// The decimal is the `%.16g` the clause gives. fmt formats it, since snprintf's
// decimal point follows a locale a DPI library may set.
// A real has no x/z, so the only way `may` can differ from `must` is the all-x
// $dumpoff section (vcd_scan_section), which prints as NaN -- iverilog's spelling,
// and the one value no real can otherwise round-trip to.
bool vcd_emit_real(const VcdVar& v, const uint64_t* must, const uint64_t* may) {
    char   buf[40];
    size_t len = 0;
    if (must[0] != may[0]) {
        std::memcpy(buf, "NaN", 3);
        len = 3;
    } else {
        const double d = v.width == 32
                           ? static_cast<double>(std::bit_cast<float>(static_cast<uint32_t>(must[0])))
                           : std::bit_cast<double>(must[0]);
        len            = fmt::format_to_n(buf, sizeof(buf), "{:.16g}", d).size;
    }
    if (!vcd_admit(1 + len + v.suffix.size())) {
        return false;
    }
    vcd_put('r');
    vcd_puts(std::string_view(buf, len));
    vcd_puts(v.suffix);
    return true;
}

// Emit one variable's value-change line for the given planes (each `v.nwords`
// little-endian words). Scalars print the value char then the id; vectors print
// `b<bits> <id>` in the shortest form LRM 21.7.2.2 allows: a reader left-extends
// with the leftmost printed digit when it is x or z and with 0 otherwise (Table
// 21-8), so leading zeros drop down to a 1 but keep one 0 before an x or z
// (Table 21-9: 0X10 is b0X10), a leading run of x or z drops to one, and a 1-MSB
// cannot be shortened. A real prints `r<decimal> <id>`, and a named event the bare
// pulse `1<id>`.
bool vcd_emit(const VcdVar& v, const uint64_t* must, const uint64_t* may, const uint64_t* z) {
    const auto bitc = [&](uint32_t i) -> char {
        const uint64_t m = 1ull << (i & 63);
        const uint32_t w = i >> 6;
        if ((z[w] & m) != 0) {
            return 'z';
        }
        if ((may[w] & m) == 0) {
            return '0';
        }
        return (must[w] & m) != 0 ? '1' : 'x';
    };
    if (v.is_real) {
        return vcd_emit_real(v, must, may);
    }
    if (v.is_event) {
        // An event occurrence has no value and no complement: VCD writes `1<id>`
        // at the instant it triggers and nothing at any other instant. Repeated
        // triggers within one instant collapse into this single pulse, which is
        // all the format can express (LRM §21.7.2.1 declares the `event` var
        // type; iverilog writes the same line).
        if (!vcd_admit(1 + v.suffix.size())) {
            return false;
        }
        vcd_put('1');
        vcd_puts(v.suffix);
        return true;
    }
    // Append the digits of bits [0, n), high first, a buffer's worth at a time: a
    // vector may be wider than the buffer. No per-character bounds check.
    const auto put_bits = [&](uint32_t n) {
        while (n != 0) {
            if (g_vcd.out_len == VcdEngine::iobuf_size) {
                vcd_flush_out();
            }
            const size_t take = std::min<size_t>(n, VcdEngine::iobuf_size - g_vcd.out_len);
            char*        wp   = g_vcd.iobuf + g_vcd.out_len;
            for (size_t k = 0; k < take; ++k) {
                wp[k] = bitc(--n);
            }
            g_vcd.out_len += take;
        }
    };
    if (v.scalar) {
        if (!vcd_admit(1 + v.suffix.size() + vcd_other_len(v))) {
            return false;
        }
        vcd_put(bitc(0));
    } else {
        // All `width` bits when the msb is 1; otherwise the bits below the leading run of
        // `msb`, with the msb written too when the reader needs it.
        const char msb  = bitc(v.width - 1);
        uint32_t   n    = v.width;
        bool       lead = false;
        if (msb != '1') {
            // `n` bits lie below the leading run of `msb`. One `msb` stands for the
            // run, except a 0 above a 1, which the reader's left-extension gives.
            n = v.width - 1;
            while (n != 0 && bitc(n - 1) == msb) {
                --n;
            }
            lead = msb != '0' || n == 0 || bitc(n - 1) != '1';
        }
        if (!vcd_admit(1 + (lead ? 1 : 0) + n + v.suffix.size() + vcd_other_len(v))) {
            return false;
        }
        vcd_put('b');
        if (lead) {
            vcd_put(msb);
        }
        put_bits(n);
    }
    // Precomputed suffix: scalar idcode+"\n", vector " "+idcode+"\n".
    vcd_puts(v.suffix);
    if (!v.other_suffix.empty()) {
        if (v.scalar) {
            vcd_put('b');
        }
        vcd_put(bitc(0));
        vcd_puts(v.other_suffix);
    }
    return true;
}

// -- Producer / sink seam --
//
// The producer (rt_vcd_flush, on the sim thread) diffs against the shadow and
// appends records; the sink (vcd_write_records, on the writer thread) turns records
// into VCD text. The split lets an FST / viewer sink replace it without touching the
// producer.

// Grow recbuf by `n` and return a pointer to the fresh region. recbuf is reserved
// to a whole handoff batch at start, so resize never reallocates -- far cheaper
// than std::vector::insert's range machinery, which dominated the producer's cost
// in profiling.
inline uint8_t* vcd_rec_grow(size_t n) {
    const size_t o = g_vcd.recbuf.size();
    g_vcd.recbuf.resize(o + n);
    return g_vcd.recbuf.data() + o;
}

void vcd_rec_time(uint64_t tick) {
    uint8_t* d = vcd_rec_grow(1 + sizeof(tick));
    d[0]       = 1;
    std::memcpy(d + 1, &tick, sizeof(tick));
}

// Append a value-change record: idx, nwords, then the must | may | z planes
// (3*nwords words, contiguous at `planes`).
void vcd_rec_change(uint32_t idx, const uint64_t* planes, uint32_t nwords) {
    const size_t pbytes = static_cast<size_t>(3) * nwords * 8;
    uint8_t*     d      = vcd_rec_grow(9 + pbytes);
    d[0]                = 0;
    std::memcpy(d + 1, &idx, 4);
    std::memcpy(d + 5, &nwords, 4);
    std::memcpy(d + 9, planes, pbytes);
}

// Diff variable `i` against its shadow; if changed (or `force`), append a change
// record and update the shadow. Returns true when a record was appended.
bool vcd_scan_var(uint32_t i, bool force) {
    VcdVar&  v  = g_vcd.vars[i];
    uint8_t* sh = v.shadow.data();
    // Cheap diff on the raw slot bytes (no plane assembly). Assemble the planes
    // only when the value actually changed.
    if (!force && std::memcmp(v.mm, sh, v.mm_bytes) == 0 &&
        (v.z_bytes == 0 || std::memcmp(v.z, sh + v.mm_bytes, v.z_bytes) == 0)) {
        return false;
    }
    uint64_t* scan = g_vcd.scratch.data();
    vcd_read_planes(v, scan);
    vcd_rec_change(i, scan, v.nwords);
    std::memcpy(sh, v.mm, v.mm_bytes);
    if (v.z_bytes != 0) {
        std::memcpy(sh + v.mm_bytes, v.z, v.z_bytes);
    }
    return true;
}

// Append one section: every variable's value, or x under $dumpoff (LRM 21.7.1.3).
// A section no variable has a value in (events alone, none triggered) is left out.
// Returns whether it was appended.
bool vcd_scan_section(VcdSection s) {
    const size_t mark     = g_vcd.recbuf.size();
    uint8_t*     d        = vcd_rec_grow(2);
    d[0]                  = 2;
    d[1]                  = static_cast<uint8_t>(s);
    uint64_t* const scan  = g_vcd.scratch.data();
    const uint32_t  nvars = static_cast<uint32_t>(g_vcd.vars.size());
    bool            any   = false;
    for (uint32_t i = 0; i < nvars; ++i) {
        VcdVar& v = g_vcd.vars[i];
        if (s == VcdSection::Off) {
            // An event has no value to make unknown. One that triggered in this step while
            // the dump was on did trigger (21.7.1.4 records what changes while dumping is
            // on), so its pulse is written; one that did not trigger is not.
            if (v.is_event) {
                if (g_vcd.epoch[i] != 0) {
                    any |= vcd_scan_var(i, false);
                }
                continue;
            }
            const uint32_t nw = v.nwords;
            std::memset(scan, 0, static_cast<size_t>(3) * nw * 8); // must = 0, z = 0
            for (uint32_t k = 0; k < nw; ++k) {
                scan[nw + k] = ~0ull; // may = all ones (x)
            }
            scan[2 * nw - 1] &= vcd_topmask(v.width);
            // The shadow is left stale: only a section resumes the dump, and it
            // states every value and rewrites the shadows.
            vcd_rec_change(i, scan, nw);
            any = true;
        } else if (!v.is_event) {
            any |= vcd_scan_var(i, true);
        } else if (g_vcd.epoch[i] != 0) {
            // An event has no current value: it shows only if it triggered in this step
            // while the dump was on, which is when rt_vcd_touch marks it.
            any |= vcd_scan_var(i, false);
        } else {
            // A trigger missed while dumping was off must not surface as a pulse later.
            std::memcpy(v.shadow.data(), v.mm, v.mm_bytes);
        }
    }
    if (!any) {
        g_vcd.recbuf.resize(mark);
        return false;
    }
    *vcd_rec_grow(1) = 3;
    return true;
}

// Add a section to those this time step ends with. 21.7.1.3 makes a checkpoint where
// $dumpoff and $dumpon execute, but the file holds one settled value per variable per
// time (21.7.1.2 starts the dump at the end of the time unit), so the sections are
// written when the step ends and each appears at most once. A section leaves the dump
// off ($dumpoff) or on (the rest), so a task run again restores the state its earlier
// section left, and the sections after that one are dropped. $dumpoff and $dumpon
// therefore alternate, and the last one run decides. Dumping is switched here, at
// the call, as the section says.
void vcd_queue_section(VcdSection s) {
    rt_vcd_active = s != VcdSection::Off;
    for (uint8_t i = 0; i < g_vcd.nsections; ++i) {
        if (g_vcd.sections[i] == s) {
            g_vcd.nsections = static_cast<uint8_t>(i + 1);
            return;
        }
    }
    g_vcd.sections[g_vcd.nsections++] = s;
}

// Writer-thread scratch for the aligned plane copy (only the writer touches it).
std::vector<uint64_t> vcd_writer_scratch;

// Format one record byte buffer to the output file. Reads only the record bytes
// and the read-only var table (no diff / shadow state), so it runs on the writer
// thread while the sim thread fills the next buffer. Each unit (a time marker, a
// section keyword or end, a value change) is admitted against $dumplimit before it is
// written, and the first one not admitted ends the dump: the rest of the buffer is dropped.
void vcd_write_records(std::span<const uint8_t> buf) {
    if (vcd_limit_hit.load(std::memory_order_relaxed)) {
        return; // capped: a buffer may begin inside the instant that was dropped
    }
    size_t p = 0;
    while (p < buf.size()) {
        const uint8_t tag = buf[p++];
        if (tag == 1) {
            uint64_t tick = 0;
            std::memcpy(&tick, &buf[p], sizeof(tick));
            p += sizeof(tick);
            char                   digits[20];
            const std::string_view text = vcd_dec_text(tick, digits);
            if (!vcd_admit(1 + text.size() + 1)) {
                return;
            }
            vcd_put('#');
            vcd_puts(text);
            vcd_put('\n');
        } else if (tag == 2) {
            const std::string_view keyword = kVcdSectionKeyword[buf[p++]];
            if (!vcd_admit(keyword.size())) {
                return;
            }
            vcd_in_section = true;
            vcd_puts(keyword);
        } else if (tag == 3) {
            if (!vcd_admit(5)) {
                return;
            }
            vcd_in_section = false;
            vcd_puts("$end\n");
        } else {
            uint32_t idx = 0, nw = 0;
            std::memcpy(&idx, &buf[p], sizeof(idx));
            p += sizeof(idx);
            std::memcpy(&nw, &buf[p], sizeof(nw));
            p += sizeof(nw);
            // Copy the (unaligned) planes into the aligned scratch (reserved to
            // 3*max_nwords at start, so no resize) before formatting.
            std::memcpy(vcd_writer_scratch.data(), &buf[p], static_cast<size_t>(3) * nw * 8);
            p += static_cast<size_t>(3) * nw * 8;
            const uint64_t* planes = vcd_writer_scratch.data();
            if (!vcd_emit(g_vcd.vars[idx], planes, planes + nw, planes + 2 * nw)) {
                return;
            }
        }
    }
}

// -- Writer thread --
//
// The sim thread fills g_vcd.recbuf and, at instant boundaries, hands a full
// buffer to the writer thread through a bounded pool: the sim thread never blocks
// on formatting or the disk unless the writer falls a whole pool behind
// (backpressure). Buffers are recycled, so steady state does not allocate. The
// var table and file are the only shared state: the table is read-only after
// vcd_start, and after the thread spawns the file is written by the writer
// alone (the header is written earlier, on the sim thread, before the spawn).
// After a crash the writer also reads the sealed part of the sim thread's buffer.

constexpr size_t kVcdBuffers      = 8;             // record buffers in the pool
constexpr size_t kVcdHandoffBytes = 64u * 1024u;   // hand off once a buffer holds this many bytes

clotho::rt::OsThread               vcd_thread;
clotho::rt::OsMutex                vcd_mu;
// Posted once per filled buffer, once to stop the writer and once by a crash
// handler, which may not signal a condition variable.
clotho::rt::OsSemaphore            vcd_wake;
clotho::rt::OsCond                 vcd_cv_free;    // sim waits for a recycled buffer
clotho::rt::OsCond                 vcd_cv_idle;    // $dumpflush waits for the writer to catch up
std::deque<std::vector<uint8_t>>   vcd_ready;      // filled buffers awaiting write
std::vector<std::vector<uint8_t>>  vcd_pool;       // recycled empty buffers
size_t                             vcd_inflight = 0;  // buffers handed off but not yet written

// The writer's last work when the process has crashed: the queued buffers, then
// the sim thread's buffer up to its last completed step. The lock keeps the sim
// thread, should another thread be the one that crashed, from taking either away.
void vcd_save() {
#if !defined(_WIN32)
    // A write to a closed pipe or past the file size limit then fails, rather than
    // ending the process with a signal other than the crash's.
    sigset_t block;
    sigemptyset(&block);
    sigaddset(&block, SIGPIPE);
    sigaddset(&block, SIGXFSZ);
    pthread_sigmask(SIG_BLOCK, &block, nullptr);
#endif
    clotho::rt::OsLock lk(vcd_mu);
    // Nothing is freed: the crashed thread may hold the allocator's lock.
    for (const std::vector<uint8_t>& buf : vcd_ready) {
        vcd_write_records(buf);
        vcd_flush_out();
    }
    vcd_write_records({ g_vcd.recbuf.data(), vcd_sealed.load(std::memory_order_acquire) });
    vcd_flush_out();
    vcd_saved.store(true, std::memory_order_release);
}

void vcd_writer_loop() {
    for (;;) {
        vcd_wake.wait();
        if (vcd_crashed.load(std::memory_order_acquire)) {
            vcd_save();
            return;
        }
        std::vector<uint8_t> buf;
        {
            clotho::rt::OsLock lk(vcd_mu);
            if (vcd_ready.empty()) {
                return; // the stop request, posted after every buffer
            }
            buf = std::move(vcd_ready.front());
            vcd_ready.pop_front();
        }
        vcd_write_records(buf);   // format + write outside the lock
        {
            clotho::rt::OsLock lk(vcd_mu);
            buf.clear();
            vcd_pool.push_back(std::move(buf));
            --vcd_inflight;
            vcd_cv_free.notify_one();
            if (vcd_ready.empty() && vcd_inflight == 0) {
                vcd_cv_idle.notify_all();
            }
        }
    }
}

// Hand the current record buffer to the writer and take a recycled one. A buffer
// ends between instants or between sections, never inside one. Blocks
// only if every pooled buffer is in flight (backpressure). A no-op on an empty
// buffer.
void vcd_handoff() {
    if (g_vcd.recbuf.empty()) {
        return;
    }
    clotho::rt::OsLock lk(vcd_mu);
    vcd_cv_free.wait(lk, [] { return !vcd_pool.empty(); });
    std::vector<uint8_t> next = std::move(vcd_pool.back());
    vcd_pool.pop_back();
    next.clear();
    vcd_ready.push_back(std::move(g_vcd.recbuf));
    ++vcd_inflight;
    g_vcd.recbuf = std::move(next);
    vcd_sealed.store(0, std::memory_order_relaxed);
    vcd_wake.post();
}

// Sim-thread side of the $dumplimit cap: has the writer reported the file full?
// It switches dumping off for the rest of the run -- a later $dumpon / $dumpall /
// $dumpvars does not restart it, since the file already carries its cutoff
// comment -- and drops the records still queued behind the cutoff.
bool vcd_capped() {
    if (!vcd_limit_hit.load(std::memory_order_acquire)) {
        return false;
    }
    rt_vcd_active   = 0;
    g_vcd.nsections = 0;
    g_vcd.recbuf.clear();
    return true;
}

} // namespace

extern "C" void rt_vcd_open(const char* path_buf,
                            uint32_t    path_len,
                            uint32_t    forward,
                            const char* call_buf,
                            uint32_t    call_len) {
    g_vcd.path          = forward != 0 ? std::string(path_buf, path_len) : unpack_string(path_buf, path_len);
    g_vcd.dumpfile_call = call_len != 0 ? std::string(call_buf, call_len) : std::string();
}

// Open the dump and write its header up to the timescale. False if the file cannot be opened.
static bool vcd_begin(void* wheel, uint64_t tick_fs) {
    if (g_vcd.path.empty()) {
        g_vcd.path = "dump.vcd";   // LRM default when $dumpfile is omitted
    }
    g_vcd.file = std::fopen(g_vcd.path.c_str(), "wb");
    if (g_vcd.file == nullptr) {
        std::fprintf(stderr, "$dumpvars: cannot open '%s'\n", g_vcd.path.c_str());
        return false;
    }
    g_vcd.iobuf   = static_cast<char*>(std::malloc(VcdEngine::iobuf_size));
    g_vcd.out_len = 0;
    // We buffer output ourselves in iobuf; make the FILE unbuffered so a bulk
    // fwrite of the rendered bytes goes straight to write() with no second copy.
    std::setvbuf(g_vcd.file, nullptr, _IONBF, 0);
    g_vcd.wheel = static_cast<rt_wheel*>(wheel);

    vcd_header({ "$date\n\tClotho simulation\n$end\n" });
    if (g_vcd.dumpfile_call.empty()) {
        vcd_header({ "$version\n\tClotho VCD dump\n$end\n" });
    } else {
        vcd_header({ "$version\n\tClotho VCD dump\n\t", g_vcd.dumpfile_call, "\n$end\n" });
    }
    vcd_write_timescale(tick_fs);
    return true;
}

static void vcd_scope(std::string_view name, uint32_t kind) {
    const char* type = kind == RT_VCD_SCOPE_BEGIN      ? "begin"
                       : kind == RT_VCD_SCOPE_FORK     ? "fork"
                       : kind == RT_VCD_SCOPE_FUNCTION ? "function"
                       : kind == RT_VCD_SCOPE_TASK     ? "task"
                                                       : "module";
    vcd_header({ "$scope ", type, " ", name, " $end\n" });
}

// `$var var_type size identifier_code reference [range] $end` (LRM 21.7.2.1).
static void vcd_var_line(const rt_vcd_row& r, std::string_view ref, std::string_view idcode) {
    // A real's value is a decimal, not a bit string, so a reader has no use for
    // its size: always 64, a shortreal's too.
    char                   size[20];
    const std::string_view width = vcd_dec_text((r.flags & RT_VCD_FLAG_REAL) != 0 ? 64 : r.width, size);
    const std::string_view range = r.range;
    vcd_header({ "$var ", r.var_type, " ", width, " ", idcode, " ", ref, range.empty() ? "" : " ", range, " $end\n" });
}

// Whether a row's name takes its values as scalar value changes (21.7.2.2).
static bool vcd_is_scalar(const rt_vcd_row& r) {
    return r.width == 1 && r.range[0] == '\0';
}

// The identifier codes of the dump vars. A value change is a scalar's or a
// vector's, so a one-bit variable with a name of either takes a second code,
// numbered after all the variables, and each change is written on both.
struct VcdCodes {
    static constexpr uint32_t none = UINT32_MAX;
    // Per dump var: whether its own code takes scalar value changes, and the
    // number of its second code.
    std::vector<uint8_t>  scalar;
    std::vector<uint32_t> other;

    // The code a `$var` line of dump var `i` gives.
    std::string of(uint32_t i, bool as_scalar) const {
        return vcd_idcode(as_scalar == (scalar[i] != 0) ? i : other[i]);
    }
};

static VcdCodes vcd_codes(std::span<const rt_vcd_row> rows) {
    uint32_t nvars = 0;
    for (const rt_vcd_row& r : rows) {
        if (r.kind == RT_VCD_ROW_VAR) {
            nvars = std::max(nvars, r.index + 1);
        } else if (r.kind == RT_VCD_ROW_ARRAY) {
            nvars = std::max(nvars, r.index + r.count);
        }
    }
    // A variable's own name decides the format of its code. One with no $var
    // line of its own takes the vector format if any of its names does.
    VcdCodes codes{ .scalar = std::vector<uint8_t>(nvars, 1), .other = std::vector<uint32_t>(nvars, VcdCodes::none) };
    std::vector<uint8_t> named(nvars, 0);
    for (const rt_vcd_row& r : rows) {
        if ((r.kind == RT_VCD_ROW_VAR || r.kind == RT_VCD_ROW_ARRAY) && (r.flags & RT_VCD_FLAG_HIDDEN) == 0) {
            const uint32_t count = r.kind == RT_VCD_ROW_ARRAY ? r.count : 1;
            std::fill_n(codes.scalar.begin() + r.index, count, vcd_is_scalar(r));
            std::fill_n(named.begin() + r.index, count, 1);
        }
    }
    for (const rt_vcd_row& r : rows) {
        if (r.kind == RT_VCD_ROW_ALIAS && named[r.index] == 0 && !vcd_is_scalar(r)) {
            codes.scalar[r.index] = 0;
        }
    }
    uint32_t next = nvars;
    for (const rt_vcd_row& r : rows) {
        if (r.kind == RT_VCD_ROW_ALIAS && vcd_is_scalar(r) != (codes.scalar[r.index] != 0) &&
            codes.other[r.index] == VcdCodes::none) {
            codes.other[r.index] = next++;
        }
    }
    return codes;
}

// Write one $var line and add the variable to the scan table. Shared by the
// scalar (RT_VCD_ROW_VAR) and per-element array (RT_VCD_ROW_ARRAY) rows; every
// variable it adds is instrumented with rt_vcd_touch at its write sites, so the
// flush needs no per-variable scan policy.
static void vcd_register(const rt_vcd_row& r,
                         std::string_view  ref,
                         const uint8_t*    mm,
                         const uint8_t*    z,
                         const VcdCodes&   codes) {
    const uint32_t width = r.width;
    const uint32_t flags = r.flags;
    VcdVar         v;
    v.mm         = mm;
    v.z          = z;
    v.width      = width;
    v.nwords     = vcd_nwords(width);
    v.narrow     = (flags & RT_VCD_FLAG_FOUR_STATE) == 0;
    v.is_real    = (flags & RT_VCD_FLAG_REAL) != 0;
    v.is_event   = (flags & RT_VCD_FLAG_EVENT) != 0;
    const uint32_t index = g_vcd.next_id++;
    v.scalar             = codes.scalar[index] != 0;
    v.idcode             = vcd_idcode(index);
    if (const uint32_t other = codes.other[index]; other != VcdCodes::none) {
        v.other_suffix = v.scalar ? " " + vcd_idcode(other) + "\n" : vcd_idcode(other) + "\n";
    }
    v.mm_bytes   = v.narrow ? (width + 7) / 8 : (2 * width + 7) / 8;
    v.z_bytes    = z != nullptr ? (width + 7) / 8 : 0;
    if (v.is_event) {
        // `mm` arrives as the address of the event VARIABLE, and the dump watches the
        // object that variable names now: its 64-bit last-trigger tick, not a value
        // slot. Diff all eight bytes, and seed the shadow with the never-triggered
        // sentinel an object starts with, so a trigger at tick 0 still reads as a
        // change.
        //
        // The object learns its dump index here, so a trigger reached through any
        // handle marks this variable dirty, and it is kept for the run because `mm`
        // now points into it. Of two dumped variables naming one object, only the
        // first registered pulses.
        static const uint64_t never = ~uint64_t{ 0 };
        rt_event*             e     = nullptr;
        std::memcpy(&e, mm, sizeof(e));
        if (e == nullptr) {
            v.mm = reinterpret_cast<const uint8_t*>(&never);
        } else {
            if (e->vcd < 0) {
                e->vcd = static_cast<int32_t>(g_vcd.vars.size());
            }
            event_keep(e);
            v.mm = reinterpret_cast<const uint8_t*>(&e->last_trig);
        }
        v.mm_bytes = sizeof(uint64_t);
        v.z_bytes  = 0;
        v.shadow.assign(v.mm_bytes, 0xFF);
    } else {
        v.shadow.assign(static_cast<size_t>(v.mm_bytes) + v.z_bytes, 0);
    }
    v.suffix = v.scalar ? v.idcode + "\n" : " " + v.idcode + "\n";
    if (v.nwords > g_vcd.max_nwords) {
        g_vcd.max_nwords = v.nwords;
    }
    if ((flags & RT_VCD_FLAG_HIDDEN) == 0) {
        vcd_var_line(r, ref, v.idcode);
    }
    g_vcd.vars.push_back(std::move(v));
}

// Whether the dump is on: set by $dumpvars / $dumpon, cleared by $dumpoff and at
// close. A plain external byte (global scope so the symbol matches the JIT's
// external reference) so the JIT can inline the check and skip the rt_vcd_touch
// call entirely when it is not.
extern "C" {
unsigned char rt_vcd_active = 0;
}

extern "C" void rt_vcd_touch(uint32_t idx) {
    // idx >= epoch.size() covers a not-dumped NBA target passed as (uint32_t)-1.
    // Setting the flag is idempotent, so no dedup / list bookkeeping is needed.
    if (rt_vcd_active && idx < g_vcd.epoch.size()) {
        g_vcd.epoch[idx] = 1;
    }
}

extern "C" void rt_vcd_touch_range(uint32_t base, uint32_t count) {
    if (!rt_vcd_active) {
        return;
    }
    uint32_t end = base + count;
    if (end > g_vcd.epoch.size()) {
        end = static_cast<uint32_t>(g_vcd.epoch.size());
    }
    for (uint32_t i = base; i < end; ++i) {
        g_vcd.epoch[i] = 1;
    }
}

static void vcd_array(const rt_vcd_row& r, const VcdCodes& codes) {
    const std::string_view leaf(r.name, r.name_len);
    const bool             escaped = (r.flags & RT_VCD_FLAG_ESCAPED) != 0;
    for (uint32_t k = 0; k < r.count; ++k) {
        // Storage index k maps to declared address left+k (ascending range) or
        // left-k (descending), matching the element-select normalization.
        const int64_t addr = r.left <= r.right ? r.left + static_cast<int64_t>(k) : r.left - static_cast<int64_t>(k);
        const std::string ref =
          (escaped ? "\\" + std::string(leaf) + " [" : std::string(leaf) + "[") + fmt::to_string(addr) + "]";
        const uint8_t*    mm  = r.mm + static_cast<size_t>(k) * r.stride;
        const uint8_t*    z   = r.z != nullptr ? r.z + static_cast<size_t>(k) * r.stride : nullptr;
        vcd_register(r, ref, mm, z, codes);
    }
}

static void vcd_row(const rt_vcd_row& r, const VcdCodes& codes) {
    const std::string_view name(r.name, r.name_len);
    switch (r.kind) {
        case RT_VCD_ROW_SCOPE:
            vcd_scope(name, r.flags);
            return;
        case RT_VCD_ROW_UPSCOPE:
            vcd_header({ "$upscope $end\n" });
            return;
        case RT_VCD_ROW_VAR:
            assert(r.index == g_vcd.vars.size() && "the design and the runtime number dump variables differently");
            vcd_register(r, name, r.mm, r.z, codes);
            return;
        case RT_VCD_ROW_ARRAY:
            assert(r.index == g_vcd.vars.size() && "the design and the runtime number dump variables differently");
            vcd_array(r, codes);
            return;
        case RT_VCD_ROW_ALIAS:
            vcd_var_line(r, name, codes.of(r.index, vcd_is_scalar(r)));
            return;
    }
    assert(false && "unknown dump row kind");
}

// Finish the header, size the buffers and start the writer thread.
static void vcd_start() {
    vcd_header({ "$enddefinitions $end\n" });
    // The scan scratch holds one variable's 3*nwords planes plus, in its tail,
    // the raw 2W-bit must|may read buffer (up to 2*max_nwords+1 words).
    g_vcd.scratch.assign(static_cast<size_t>(5) * g_vcd.max_nwords + 2, 0);
    // Dirty set: one epoch flag per var, set by rt_vcd_touch and scanned +
    // cleared in index order at flush.
    g_vcd.epoch.assign(g_vcd.vars.size(), 0);
    vcd_writer_scratch.reserve(static_cast<size_t>(3) * g_vcd.max_nwords);
    // Size every record buffer to hold a full handoff batch plus one more whole
    // instant or section, so the producer never allocates. The worst case is a
    // full-dump change for every variable plus a time marker and the two section
    // records. Spawn the writer only after the header is fully written on this
    // (sim) thread, so file access never overlaps.
    size_t instant_bytes = 1 + sizeof(uint64_t) + 3; // time marker, section open and end
    for (const VcdVar& v : g_vcd.vars) {
        instant_bytes += 1 + 2 * sizeof(uint32_t) + static_cast<size_t>(3) * v.nwords * 8;
    }
    const size_t cap = kVcdHandoffBytes + instant_bytes;
    g_vcd.recbuf.reserve(cap);
    vcd_pool.clear();
    for (size_t k = 0; k < kVcdBuffers; ++k) {
        std::vector<uint8_t> b;
        b.reserve(cap);
        vcd_pool.push_back(std::move(b));
    }
    vcd_inflight = 0;
    vcd_sealed.store(0, std::memory_order_relaxed);
    vcd_crashed.store(false, std::memory_order_relaxed);
    vcd_saved.store(false, std::memory_order_relaxed);
    if (!vcd_wake.open() || !vcd_thread.start(vcd_writer_loop)) {
        format_fatal("$dumpvars: cannot start the VCD writer thread");
    }
#if !defined(_WIN32)
    vcd_writer_pid = getpid();
#endif
    vcd_writer_live.store(true, std::memory_order_release);
    g_vcd.started = true;
}

// The simulation time of the wheel the dump runs on, or 0 when it has none (a call without one).
static uint64_t vcd_now() {
    return g_vcd.wheel != nullptr ? unwrap(g_vcd.wheel)->now() : 0;
}

extern "C" void rt_vcd_dumpvars(void* wheel, uint64_t tick_fs, const rt_vcd_row* rows, uint32_t n) {
    // Only the first call starts the dump. A later one changes nothing: a dump that
    // $dumpoff suspended is resumed by $dumpon alone (21.7.1.3), and the variables of
    // a running one are all dumped already. A call at a later time, which 21.7.1.2
    // does not allow, is ignored the same way, and reported once.
    if (g_vcd.started) {
        if (vcd_now() != g_vcd.start_tick && !g_vcd.late_dumpvars_reported) {
            g_vcd.late_dumpvars_reported = true;
            std::fprintf(stderr,
                         "$dumpvars: called at a later simulation time than the first $dumpvars; "
                         "21.7.1.2 requires all $dumpvars calls at the same time, so this call has no effect\n");
        }
        return;
    }
    if (!vcd_begin(wheel, tick_fs)) {
        return;
    }
    g_vcd.start_tick = vcd_now();
    const VcdCodes codes = vcd_codes({ rows, n });
    for (uint32_t i = 0; i < n; ++i) {
        vcd_row(rows[i], codes);
    }
    vcd_start();
    vcd_queue_section(VcdSection::Vars); // the step lists every variable's value
}

extern "C" void rt_vcd_flush(uint64_t tick) {
    if (g_vcd.file == nullptr || vcd_capped() || (!rt_vcd_active && g_vcd.nsections == 0)) {
        return;
    }
    const uint32_t nvars = static_cast<uint32_t>(g_vcd.vars.size());
    // Produce a time marker followed by this step's sections, or else by the changed
    // variables; drop the marker if there is neither (no-change instants emit
    // nothing). Scan in index order, reading + diffing only the variables the dirty
    // set marked. No per-instant sort: index order is byte-identical to a full scan
    // for free, and the epoch check skips the expensive read/diff for the rest.
    const size_t mark = g_vcd.recbuf.size();
    if (tick != g_vcd.last_tick) {
        vcd_rec_time(tick);
    }
    bool any = false;
    if (g_vcd.nsections != 0) {
        for (uint8_t k = 0; k < g_vcd.nsections; ++k) {
            if (vcd_scan_section(g_vcd.sections[k])) {
                any = true;
                if (g_vcd.recbuf.size() >= kVcdHandoffBytes) {
                    vcd_handoff(); // a buffer has room for one section past the mark
                }
            }
        }
        std::fill(g_vcd.epoch.begin(), g_vcd.epoch.end(), uint8_t{ 0 });
        g_vcd.nsections = 0;
    } else {
        // Hot loop over one dense byte array (no fat-struct access): scan a var
        // iff it was written this instant.
        uint8_t* ep = g_vcd.epoch.data();
        for (uint32_t i = 0; i < nvars; ++i) {
            if (ep[i] != 0) {
                ep[i] = 0;
                any |= vcd_scan_var(i, false);
            }
        }
    }
    if (!any) {
        g_vcd.recbuf.resize(mark);
    } else {
        g_vcd.last_tick = tick;
    }
    vcd_sealed.store(g_vcd.recbuf.size(), std::memory_order_release);
    // Hand the batch to the writer once it is large enough; small instants
    // accumulate to amortize the handoff. The remainder flushes at $dumpflush /
    // close. A step that leaves the dump off hands off at once, as no later step
    // adds to the batch.
    if (!rt_vcd_active || g_vcd.recbuf.size() >= kVcdHandoffBytes) {
        vcd_handoff();
    }
}

extern "C" void rt_vcd_off(void) {
    if (rt_vcd_active) {
        vcd_queue_section(VcdSection::Off);
    }
}

extern "C" void rt_vcd_on(void) {
    // No effect on a dump that is running.
    if (g_vcd.started && !rt_vcd_active && !vcd_capped()) {
        vcd_queue_section(VcdSection::On);
    }
}

extern "C" void rt_vcd_all(void) {
    if (rt_vcd_active) {
        vcd_queue_section(VcdSection::All);
    }
}

extern "C" void rt_vcd_limit(uint64_t bytes) {
    // Legal before or after $dumpvars; the writer admits the new cap at its next unit. A cap
    // already passed is honoured there, not here, so the cutoff comment is always written by the
    // thread that owns the file.
    vcd_limit.store(bytes, std::memory_order_relaxed);
}

extern "C" void rt_vcd_dumpflush(void) {
    if (g_vcd.file == nullptr) {
        return;
    }
    // Hand off any buffered records and wait until the writer has drained
    // everything, then push the file's own buffer to the OS. Waiting until the
    // writer is idle means no write is in flight, so the fflush cannot race it.
    vcd_handoff();
    clotho::rt::OsLock lk(vcd_mu);
    vcd_cv_idle.wait(lk, [] { return vcd_ready.empty() && vcd_inflight == 0; });
    vcd_flush_out();   // writer is idle -> no concurrent append into iobuf
    std::fflush(g_vcd.file);
}

// How long a crash handler waits on a writer that writes nothing.
static constexpr int kVcdCrashIdleMs = 1000;

extern "C" void rt_vcd_crash_flush(void) {
#if !defined(_WIN32)
    // Nothing to do without a writer, in a forked child, when the writer is what
    // crashed, or when a flush is already under way.
    if (!vcd_writer_live.load(std::memory_order_acquire) || getpid() != vcd_writer_pid || vcd_thread.is_current() ||
        vcd_crashed.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    vcd_wake.post();
    const timespec millisecond{ .tv_sec = 0, .tv_nsec = 1000000 };
    uint32_t       seen = vcd_progress.load(std::memory_order_relaxed);
    for (int idle = 0; idle < kVcdCrashIdleMs && !vcd_saved.load(std::memory_order_acquire); ++idle) {
        nanosleep(&millisecond, nullptr);
        if (const uint32_t now = vcd_progress.load(std::memory_order_relaxed); now != seen) {
            seen = now;
            idle = 0;
        }
    }
#endif
}

// Stop the writer thread and reset all threading state. Safe to call when no
// thread was ever spawned (a $dumpvars that never ran).
static void vcd_shutdown_writer() {
    if (vcd_thread.joinable()) {
        vcd_wake.post();
        vcd_thread.join();
        vcd_writer_live.store(false, std::memory_order_release);
        vcd_wake.close();
    }
    vcd_ready.clear();
    vcd_pool.clear();
    vcd_inflight = 0;
    // The cap outlives the engine struct (both threads read it), so it resets here
    // with the rest of the cross-thread state.
    vcd_limit.store(0, std::memory_order_relaxed);
    vcd_limit_hit.store(false, std::memory_order_relaxed);
    vcd_in_section = false;
}

extern "C" void rt_vcd_close(void) {
    if (g_vcd.file == nullptr) {
        vcd_shutdown_writer();
        g_vcd = VcdEngine{};
        return;
    }
    if (rt_vcd_active || g_vcd.nsections != 0) {
        const uint64_t now = g_vcd.wheel != nullptr ? unwrap(g_vcd.wheel)->now() : 0;
        rt_vcd_flush(now);
    }
    vcd_handoff();            // push the final partial buffer
    vcd_shutdown_writer();    // drain + join the writer before touching the file
    vcd_flush_out();          // writer joined -> flush the last rendered bytes
    std::fflush(g_vcd.file);
    std::fclose(g_vcd.file);
    std::free(g_vcd.iobuf);
    g_vcd         = VcdEngine{}; // reset for the next simulation in this process
    rt_vcd_active = 0;
}
