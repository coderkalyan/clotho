// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Internal to the runtime: helpers and state shared by more than one
// src/runtime/ file. Only those files include this.

#pragma once

#include "Runtime.h"

#include "Coverage.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cassert>
#include <cerrno>
#include <charconv>
#include <cinttypes>
#include <cmath>
#include <csetjmp>
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <optional>
#include <queue>
#include <random>
#include <string>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
// First, in a group of its own: psapi.h uses its types.
#include <windows.h>

#include <io.h>
#include <locale.h>
#include <psapi.h>
#else
#include <locale.h>
#include <signal.h>
#include <sys/resource.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <xlocale.h>
#endif
#endif

#include <ankerl/unordered_dense.h>
#include <fmt/color.h>

#include "Format.h"
#include "GcBuffers.h"
#include "Os.h"
#include "Wheel.h"

namespace rt_internal {

// The runtime's monomorphization: every fired timer is handed back as the C-ABI
// rt_timer its callback was declared with, plus the single opaque context pointer
// the design threads through rt_wheel_tick.
using RuntimeWheel = clotho::Wheel<rt_timer, void*>;

// rt_timer is a layout-compatible mirror of clotho::Timer, so a node can cross
// the C ABI by pointer cast rather than a copy. Keep the two in lockstep.
static_assert(sizeof(rt_timer) == sizeof(clotho::Timer));
static_assert(alignof(rt_timer) == alignof(clotho::Timer));
static_assert(offsetof(rt_timer, next) == offsetof(clotho::Timer, next));
static_assert(offsetof(rt_timer, on_expire) == offsetof(clotho::Timer, on_expire));

// What one simulation's rt_wheel holds.
struct WheelState {
    RuntimeWheel wheel;
    // The running thread, when it may not schedule an event (rt_caller_swap).
    const rt_caller* caller = nullptr;
};

// rt_wheel is opaque inline storage the caller owns; the state is constructed in
// place by rt_wheel_init. The storage must be big and aligned enough to hold it.
static_assert(sizeof(WheelState) <= sizeof(rt_wheel));
static_assert(alignof(WheelState) <= alignof(rt_wheel));

inline WheelState* state_of(rt_wheel* w) {
    return reinterpret_cast<WheelState*>(w->storage);
}

inline RuntimeWheel* unwrap(rt_wheel* w) {
    return &state_of(w)->wheel;
}

// -- $timeformat / %t state --

// The single global %t format, set by $timeformat and seeded by
// rt_timeformat_init at startup. The simulator is single-threaded, so a plain
// global is sufficient (LRM §20.4.3).
struct TimeFormat {
    // Femtoseconds per design tick; converts a tick-valued %t argument to fs.
    uint64_t tick_fs = 1;
    // Display time-unit exponent (10^units seconds).
    int32_t units = 0;
    // Fractional digits printed after the decimal point.
    int32_t precision = 0;
    // Minimum field width of the number + suffix (space-padded on the left).
    int32_t min_width = 20;
    // String appended after the number (e.g. " ns").
    std::string suffix;
};

// NOTE: Globals with a non-trivial destructor are declared `extern` here and
// defined in one .cpp. As `inline` variables, clang guards their initialization
// with __cxa_guard_acquire, which an executable's runtime does not link (no C++
// library).
extern TimeFormat timeformat;

void render_fs(std::string& out, unsigned __int128 fs, bool negative);
void render_time(std::string& out, uint64_t ticks, bool negative);
void render_time_real(std::string& out, double ticks);

[[noreturn]] void format_fatal(const std::string& what);

// A format string that only existed at RUN TIME asked the renderer for something
// it cannot do. Unlike format_fatal this is a design error, not a broken
// invariant: LRM §21.3.3 lets $sformat / $sformatf take a format built at run
// time, and nothing then checks its contents until here, so every rejection
// lower/SystemTasks.cpp's check_specifier makes at compile time has to be made again with the
// text in hand. Reported in the ordinary located-fatal shape (headline, source
// caret, simulation time) and defined with that block below.
[[noreturn]] void dynfmt_fatal(const rt_fmt_dyn* dyn, const std::string& what);
void              dynfmt_warn(const rt_fmt_dyn* dyn, const std::string& what);

// A specifier rendered back as source text, so a dynfmt_fatal headline can name
// the conversion the format asked for.
inline std::string spec_name(char conv) {
    return std::string("%") + conv;
}

// -- $display formatting --

// Low-`w`-bits mask (all ones for w >= 64).
inline uint64_t width_mask(uint32_t w) {
    return w >= 64 ? ~uint64_t{ 0 } : ((uint64_t{ 1 } << w) - 1);
}

// Number of 64-bit words a `width`-bit plane occupies (>= 1).
inline uint32_t plane_words(uint32_t width) {
    return width == 0 ? 1 : (width + 63) / 64;
}

uint64_t bit_group(const uint64_t* p, uint32_t words, uint32_t off, uint32_t bits);

void render_digits(std::string& out, const uint64_t* val, const uint64_t* xz, const uint64_t* z, uint32_t words,
                   uint32_t width, uint32_t bits);

std::string wide_udec(const uint64_t* w, uint32_t words);

uint32_t wide_dec_maxlen(uint32_t width, bool is_signed);

// Forward declarations: the rt_string representation lives below with the
// other string internals; %s rendering needs these two.
inline uint64_t    str_len(const rt_string* s);
inline const char* str_data(const rt_string* s);

uint32_t dec_digits(uint64_t v);

void render_arg(std::string& out, const rt_arg& a, const clotho::FormatSpec& spec,
                const rt_fmt_dyn* dyn = nullptr);

void render_unformatted(std::string& out, const rt_arg& a, bool four_state);

// Backing storage for a descriptor coerce_dyn_arg had to synthesize. The rt_arg
// planes are pointers, so the words they name have to outlive the render call --
// the caller owns one of these per specifier.
struct CoercedArg {
    rt_arg   arg{};
    uint64_t val  = 0;
    // Every synthesized value is two-state; one shared zero word serves both the
    // xz and z planes, which render_arg dereferences unconditionally for %d.
    uint64_t zero = 0;
};

int64_t sat_round_i64(double v);

int64_t integral_time_ticks(const rt_arg& a, uint64_t mul);

const rt_arg& coerce_dyn_arg(const rt_arg& a, char conv, CoercedArg& scratch, const rt_fmt_dyn* dyn);

void render_p_scalar(std::string& out, const rt_arg& a);

// Append the `n` bytes at `p` as a string literal (LRM 5.9), as `%p` prints a string.
void append_quoted(std::string& out, const char* p, uint64_t n);

void render(std::string& out, std::string_view fmt, uint32_t argc, const rt_arg* argv, const rt_fmt_dyn* dyn = nullptr);

// One channel or FD: its stream, null when not open, and the errno its most recent
// operation left, 0 for none (LRM 21.3.7).
//
// Every read, write and repositioning of `file` goes through this, because C
// libraries differ in what they do on their own. C leaves a read after a write
// undefined, and the reverse, without a call between them (C23 7.23.5.3); they
// disagree on the position of a stream opened for append; and on pushed back
// characters, which are therefore kept here rather than given to ungetc. The end of
// file is kept here too, because C's indicator is also cleared by the calls made
// only to change direction.
//
// The position is that of the next character read or written (LRM 21.3.5). Output
// moves it, and so is a repositioning, which drops pushed back characters. $ungetc
// is part of reading, so the change to output is the one place where a write drops
// them. An operation the file's type does not allow changes nothing. A pipe has no
// position, so its pushed back characters stay for the next read.
struct Stream {
    std::FILE* file  = nullptr;
    int        error = 0;
    // Whether an operation failed since the last read, which may have left the stream's
    // error indicator set.
    bool stale    = false;
    bool readable = true;
    bool writable = true;
    bool append   = false; // all output goes to the end of the file (LRM 21.3.5)
    bool eof      = false; // $feof: a read reached the end (LRM 21.3.8)
    enum class Access : uint8_t { Positioned, Read, Wrote } last = Access::Positioned;
    std::string pushed; // by $ungetc, the last one to be read first

    void record(int code) {
        error = code;
        stale = stale || code != 0;
    }

    // The next character, or EOF.
    int get() {
        if (!readable) {
            return std::fgetc(file); // fails
        }
        enter(Access::Read);
        if (!pushed.empty()) {
            const auto c = static_cast<unsigned char>(pushed.back());
            pushed.pop_back();
            return c;
        }
        const int c = std::fgetc(file);
        eof         = eof || (c == EOF && std::feof(file) != 0);
        return c;
    }

    // Changes between input and output, with the call C needs in between (C23
    // 7.23.5.3). Output after input, or to an append file, first moves to where it
    // goes; any other output is already there, and a move would take stdout, which
    // two Streams and child processes write, back to where the library last saw it.
    void enter(Access next) {
        if (last == next) {
            return;
        }
        if (next == Access::Wrote && (append || last == Access::Read)) {
            reposition(0, append ? SEEK_END : SEEK_CUR); // fails on a pipe
        } else if (next == Access::Read && last == Access::Wrote) {
            std::fflush(file);
        }
        last = next;
    }

    void unget(int c) {
        enter(Access::Read);
        pushed.push_back(static_cast<char>(c));
        std::clearerr(file); // no longer at the end of the file
        eof = false;
    }

    // The offset of the next character: one less for each pushed back, and not below 0.
    // Negative, with errno set, where the file has no position.
    long tell() const {
        const long pos = std::ftell(file);
        return pos < 0 ? pos : std::max(pos - static_cast<long>(pushed.size()), 0L);
    }

    // As fseek, from the position tell() gives: $fseek and $rewind.
    bool seek(long offset, int whence) {
        if (!reposition(offset, whence)) {
            return false;
        }
        eof = false;
        return true;
    }

    // Moves the position. A success drops the pushed back characters.
    bool reposition(long offset, int whence) {
        if (whence == SEEK_CUR && !pushed.empty()) {
            const long pos = tell();
            if (pos < 0) {
                return false;
            }
            offset += pos;
            whence = SEEK_SET;
        }
        if (std::fseek(file, offset, whence) != 0) {
            return false;
        }
        pushed.clear();
        last = Access::Positioned;
        return true;
    }

    // Writes at tell(), or at the end of a file opened for append; -> 0, or the errno.
    int write(std::string_view out) {
        if (out.empty()) {
            return 0;
        }
        if (writable) {
            enter(Access::Wrote);
        }
        return std::fwrite(out.data(), 1, out.size(), file) != out.size() ? errno : 0;
    }

    // -> 0, or the errno. There is nothing to write out on a stream that cannot be
    // written or was last read, and C leaves flushing those undefined.
    int flush() {
        return writable && last != Access::Read && std::fflush(file) != 0 ? errno : 0;
    }
};

// MCD channels indexed by bit position; [0] is the preopened standard output. A
// one-argument $fopen claims the lowest free channel in [1, 30].
extern std::array<Stream, 31> mcd_channels;

// FD streams indexed by (descriptor & ~kFdBit); [0]/[1]/[2] are stdin/stdout/
// stderr. A closed slot is reused before the vector grows.
extern std::vector<Stream> fd_streams;

// The error of descriptor 0, which names no stream: that of the most recent $fopen,
// which returns 0 on failure, or operation on 0.
inline int zero_fd_error = 0;

void io_ensure_init();

std::string unpack_ascii(const char* buf, uint32_t len);
std::string unpack_string(const char* buf, uint32_t len);

// -- SystemVerilog string representation --
//
// Small-string optimization over the 32 opaque bytes of an rt_string (Runtime.h).
// Two forms, discriminated by the MSB of byte 31:
//
//   inline: bytes[0..29] hold up to 30 characters; byte[len] is a NUL
//           terminator; byte 31 holds len. 32 zero bytes are therefore the empty
//           string, so zeroed storage is a constructed handle.
//   heap:   a StrHeap {ptr, len, cap} occupies bytes[0..23]; byte 31 is 0x80. The
//           buffer is always cap+1 bytes so byte[len] can hold the terminator.
//
// NOTE: byte 31 holds the length rather than the remaining capacity (fbstring's
// form, where a full string's zero marker doubles as its terminator). That form
// buys a 31st inline character and costs the all-zero empty string; zero-is-empty
// was chosen (docs/design/data-model.md).
//
// The length is explicit (O(1) str_len) and authoritative; a NUL terminator is
// ALSO maintained at byte[len] so str_data() is a valid C string (C interop /
// DPI). A string variable holds no NUL (LRM 6.16, store_string_value), but a
// temporary that carries text to or from an array of byte may — only a C-string *view*
// truncates at the first; every clotho op uses the length. A heap buffer never
// shrinks back to inline —
// the capacity is kept for reuse so reassignment in a loop stops allocating.
//
// A heap-form handle may be BORROWED (Runtime.h, rt_string_heap_flag): the backend
// builds one over constant bytes for an instance's path, so its `ptr` is not the
// handle's to write or free. Only a source operand ever sees one -- every
// writer or releaser here is handed a handle that was init'd -- so nothing in
// this file tells the two apart.

constexpr uint64_t      str_inline_cap = rt_string_inline_cap; // 30 (see Runtime.h)
constexpr unsigned char str_heap_flag  = rt_string_heap_flag;

// The heap form's header, memcpy'd in and out of the handle bytes. Runtime.h
// defines it: the backend builds a borrowed handle in this form.
using StrHeap = rt_string_heap;
static_assert(sizeof(StrHeap) == 24);
static_assert(sizeof(StrHeap) < sizeof(rt_string));
static_assert(alignof(StrHeap) <= alignof(rt_string));

inline bool str_is_heap(const rt_string* s) {
    return (s->storage[31] & str_heap_flag) != 0;
}

inline StrHeap str_heap(const rt_string* s) {
    StrHeap h;
    std::memcpy(&h, s->storage, sizeof(h));
    return h;
}

inline void str_set_heap(rt_string* s, const StrHeap& h) {
    std::memcpy(s->storage, &h, sizeof(h));
    s->storage[31] = str_heap_flag;
}

inline uint64_t str_len(const rt_string* s) {
    return str_is_heap(s) ? str_heap(s).len : s->storage[31];
}

inline const char* str_data(const rt_string* s) {
    return str_is_heap(s) ? str_heap(s).ptr : reinterpret_cast<const char*>(s->storage);
}

inline char* str_data(rt_string* s) {
    return str_is_heap(s) ? str_heap(s).ptr : reinterpret_cast<char*>(s->storage);
}

// Core write path: s = the n bytes at p. p may alias s's own buffer (memmove on
// the in-place paths; on the grow path the new buffer is filled before the old
// one is freed).
inline void str_assign(rt_string* s, const char* p, uint64_t n, const rt_alloc_site* site) {
    if (!str_is_heap(s)) {
        if (n <= str_inline_cap) {
            if (n != 0) {
                std::memmove(s->storage, p, n);
            }
            s->storage[n]  = 0; // NUL terminator (n <= 30, so never the length byte)
            s->storage[31] = static_cast<unsigned char>(n);
            return;
        }
        char* buf = static_cast<char*>(rt_alloc_checked(n + 1, site, rt_diag_now()));
        std::memcpy(buf, p, n);
        buf[n] = 0;
        str_set_heap(s, StrHeap{ buf, n, n });
        return;
    }
    StrHeap h = str_heap(s);
    if (n <= h.cap) {
        if (n != 0) {
            std::memmove(h.ptr, p, n);
        }
        h.ptr[n] = 0; // buffer is cap+1 bytes, so byte[n] is in range
        h.len    = n;
        str_set_heap(s, h);
        return;
    }
    // Geometric growth so repeated append-style reassignment amortizes.
    const uint64_t cap = h.cap * 2 > n ? h.cap * 2 : n;
    char*          buf = static_cast<char*>(rt_alloc_checked(cap + 1, site, rt_diag_now()));
    std::memcpy(buf, p, n);
    buf[n] = 0;
    buffer_free(h.ptr, h.cap + 1);
    str_set_heap(s, StrHeap{ buf, n, cap });
}

// Store the `n` bytes of text at `p` into a string variable, which holds no NUL (LRM
// 6.16). The bytes at `p` are compacted in place.
inline void store_string_value(rt_string* s, char* p, uint64_t n, const rt_alloc_site* site) {
    str_assign(s, p, static_cast<uint64_t>(std::remove(p, p + n, '\0') - p), site);
}

// One xoshiro256++ step against a thread's RNG state. Byte-for-byte the
// same recurrence the backend inlines at each $urandom site
// (`emit_xoshiro_next` in ir/llvm/Ops.cpp), so a shuffle drawing from that
// state leaves the stream consistent for subsequent inlined $urandom draws.
inline uint64_t xoshiro_next(uint64_t* s) {
    const auto rotl = [](uint64_t x, unsigned k) { return (x << k) | (x >> (64 - k)); };
    const uint64_t result = rotl(s[0] + s[3], 23) + s[0];
    const uint64_t t      = s[1] << 17;
    uint64_t       n2     = s[2] ^ s[0];
    uint64_t       n3     = s[3] ^ s[1];
    const uint64_t n1     = s[1] ^ n2;
    const uint64_t n0     = s[0] ^ n3;
    n2 ^= t;
    n3    = rotl(n3, 45);
    s[0]  = n0;
    s[1]  = n1;
    s[2]  = n2;
    s[3]  = n3;
    return result;
}

// The single active $monitor (LRM 21.2.2): its body's ramp function pointer and
// the record of the instance the body belongs to (its first argument), the monitor
// flag (LRM 21.2.3, on at the beginning of simulation), and the image of the
// argument values at the last display, for change detection (monitor_key_image).
// `primed` is false until the first display of a list, forcing that first print.
// `immediate` marks the display of the body $monitoron runs; `rebase` says that
// display turned the flag on from off and so sets the baseline (rt_monitor_emit).
struct MonitorState {
    void*       ramp      = nullptr;
    void*       record    = nullptr;
    bool        enabled   = true;
    bool        has       = false;
    bool        primed    = false;
    bool        immediate = false;
    bool        rebase    = false;
    std::string last;
};
extern MonitorState g_monitor;

// FIFO queue of ramped-but-not-yet-resumed $strobe coroutine handles for the
// current time step (LRM 21.2.2). One growable buffer reused across
// instants: rt_strobe_pop advances a read cursor and only clears (never
// deallocates) once fully drained, so steady-state $strobe use allocates once.
extern std::vector<void*> g_strobe_queue;
inline size_t             g_strobe_read = 0;

double text_to_real(const char* first, const char* last);

void real_to_words(double v, uint64_t* out, uint32_t words);

double wide_to_double(const uint64_t* val, uint32_t width, bool is_signed);
float  wide_to_float(const uint64_t* val, uint32_t width, bool is_signed);

// LRM 21.3.4.3 a): blanks, tabs, newlines and formfeeds. A carriage return is part of a newline, and a
// vertical tab is no white space (docs/LRM_NOTES.md, note 69).
inline bool scan_ws(int c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

void append_finish_time(std::string& out, uint64_t now);

// ---- Deferred reports (Reports.cpp) ----

// Issue the queued unique / priority violation reports. A $finish ends the step before
// its Observed region, which would issue them.
void flush_violations();
// Drop what is queued and return every generation counter to the pool.
void deferred_reset();

// ---- Cover statements (docs/design/functional-coverage.md) ----
//
// A `cover` site files its counts with an rt_severity of level Cover, which prints nothing:
// `fmt` is "<op>\x1f<kind>\x1f<ordinal>\x1f<file:line>" and the site's name is what the
// banner, the instance path and the scope text after it spell. Op 'r' files the counts it
// carries (one: hits; two: attempts then matches; none: declares the site), op 'h' is one
// matured hit of a deferred cover. The sites are listed by rt_cover_report in the order they
// were first filed, which is the order the Final processes ran, so a design reports the same
// way every time.
struct CoverSite {
    std::string kind;
    std::string where;
    std::string name;
    uint64_t    attempts     = 0;
    uint64_t    matches      = 0;
    bool        has_attempts = false;
};

// What a record says of its site, resolved while the banner and path still exist: a
// deferred one is held until it matures.
struct CoverRef {
    char        op = 'r';
    std::string kind;
    std::string where;
    std::string name;
};

CoverRef cover_ref(const char* banner, const rt_string* path, const char* tail, std::string_view fmt);
void     cover_file(const CoverRef& ref, uint32_t argc, const rt_arg* argv);
// Write the sites filed so far to `f` (the `--coverage` report; null writes nothing), then
// forget them: a report is one run's.
void cover_sites_write(std::FILE* f);

// Set by a fatal severity report: rt_sim_run folds it into the exit status.
inline bool g_fatal_seen = false;

// The line of a severity report; `path` and `tail` may be null (see rt_severity).
std::string severity_line(int32_t          level,
                          const char*      banner,
                          const rt_string* path,
                          const char*      tail,
                          std::string_view fmt,
                          uint32_t         argc,
                          const rt_arg*    argv);

// ---- Located diagnostics (Reports.cpp) ----

// What a located diagnostic calls itself: a warning is yellow, the rest red.
enum class ReportKind : uint8_t { Warning, Error, Fatal, Internal };

// "<kind>: <headline>", `loc` and its source line under a caret, then one
// "  note:" line per entry of `notes`.
struct Report {
    ReportKind               kind;
    std::string              headline{};
    const rt_loc*            loc = nullptr; // null: no location or source line
    std::vector<std::string> notes{};
    // A second span of `loc`'s line, underlined with `-`; column 0 for none.
    int32_t under_column = 0;
    size_t  under_width  = 0;
};

// Print `r` on stderr after the design's own buffered output.
void              print_report(const Report& r);
[[noreturn]] void fatal_report(const Report& r);
// How a run-time fatal ends the run: there is no settled state to hand back to the
// host mid-instant, so the dump is closed while the design state is still live and
// the process exits with status 1.
[[noreturn]] void fatal_exit();

// Reports made so far, keyed by twice the address of the access site; bounds adds
// its write direction, so a read and a write there are counted apart.
extern ankerl::unordered_dense::map<uint64_t, uint32_t> g_report_hits;

// A diagnostic of a $readmemh / $readmemb load (LRM 21.4): `headline` says what is wrong
// and `note` what the load did about it. An error is one the load ends on (the caller
// returns), a warning one it goes on after. Located at the task's call (`site`, null where
// there is none: a unit test), and quiet after a few from one site, as the other run-time
// reports are.
void mem_load_report(const rt_loc* site, bool error, const std::string& headline, const std::string& note);

// ---- Stale `ref` through a restructured container (LRM 13.5.2) ----

// Whether a stale `ref` dereference warns and continues instead of ending the
// run (--loose-stale-ref). Process-wide like g_system_access: the host sets it
// once before the design runs, and the simulation thread only reads it.
inline int g_ref_stale_warn = 0;

// ---- Checked heap allocation ----

// The wheel rt_sim_run is currently driving, so a cold diagnostic can report a
// simulation time without every allocating entry point carrying one across the
// ABI. Written once per run on the simulation thread and read only from a
// failure path.
inline const rt_wheel* g_diag_wheel = nullptr;

[[noreturn]] void alloc_fatal(const rt_alloc_site* site, uint64_t now, const std::string& headline);

// The `i`-th entry of an associative array in key order, for i < rt_assoc_num(h): its key
// bytes and its element slot. Valid until the next mutation of `h`.
struct AssocEntry {
    std::string_view key;
    uint8_t*         slot;
};
AssocEntry assoc_entry(const rt_assoc* h, uint64_t i);

void dynfmt_fatal(const rt_fmt_dyn* dyn, const std::string& what);

// The `$random` generator, implementing the algorithm IEEE Std 1800-2023 Annex N
// defines. `$random` is rtl_dist_uniform(seed, INT32_MIN, INT32_MAX): a 32-bit
// LCG (seed = 69069*seed + 1) whose high bits build an IEEE single in [1, 2),
// scaled to a full-range signed 32-bit result. Only the low 32 bits of the LCG
// state feed the float trick and they evolve independently of any higher bits,
// so a plain uint32_t state reproduces the Annex's stream exactly.
//
// The float/double steps follow the Annex's arithmetic step for step: each one
// rounds, and algebraically folding them diverges from the defined stream, so
// they must not be reassociated (no fast-math).

// The unseeded global $random stream. Starts at 0, which the algorithm remaps
// to 259341593 on the first draw, so an unseeded run draws the same
// deterministic stream every time.
inline uint32_t g_random_seed = 0;

// The command-line plusarg list (LRM §21.6), threaded from the host before
// the design runs. Process-global, like g_random_seed above — matches the
// single-simulator-per-process model.
extern std::vector<std::string> g_plusargs;

size_t shortest_double(char* out, double d);

// ---- The log of nonblocking updates (Scheduler.cpp) ----
//
// Calls `visit` on every record of the log, oldest first.
void nba_log_visit(void (*visit)(rt_nba_rec* rec));

// ---- Event objects the runtime keeps alive (Scheduler.cpp) ----
//
// Calls `visit` on every event handle held where the collector does not scan: the
// NBA pending chain, the `->> #d e` timers, the `->> @(x) e` subscriptions on a
// signal and the events a dump watches. The collector marks each as a root.
void event_gc_roots(void (*visit)(void* handle));

// -- randomize() sessions (Randomize.cpp) --
void rand_reset();
// Which object of the call `token` its driver is at (rt_rand_at).
uint32_t rand_object_index(uint64_t token);
// Take a static variable of the call `token` for its constraint solve, so that no object
// assigns it from a draw; false if something else has taken it.
bool rand_claim(uint64_t token, const void* variable);
// Whether `object` is one of those the call `token` randomizes.
bool rand_in_call(uint64_t token, uint64_t object);
// The objects of the call, those whose soft constraints have the lowest priority first
// (LRM 18.5.13.1): what an object's rand handles lead to below the object, a handle
// declared later above an earlier one, and an object with several handles at its highest
// place.
void rand_soft_order(uint64_t token, std::vector<uint64_t>& objects);
// The generator every value of the call comes from (LRM 18.14.3).
uint64_t* rand_rng(uint64_t token);
// Whether the session has a stashed inline block (rt_crv_stash).
bool& rand_has_inline(uint64_t token);
// Set by Constraints.cpp, so that nothing else refers to it and libcrv is linked only
// into designs that have constraints: drops the solvers when a run starts.
inline void (*g_crv_reset)() = nullptr;
// The objects of the calls in progress.
void rand_gc_roots(void (*visit)(void* handle));

// What waits on an event object is reachable only while that event is: the event a
// `->> @(e) f` would trigger, and the value a `x <= @(e) v` staged. For every
// control event `reached` accepts, calls `visit` on the first and `scan` on the
// record of the second. Marking one of them can make another control reachable, so
// the collector repeats this until it marks nothing.
void event_gc_waiting(bool (*reached)(void* handle), void (*visit)(void* handle),
                      void (*scan)(const uint8_t* base, uint64_t bytes));

// Called once marking is complete: drops what waits on a control event `reached`
// rejects, which nothing can trigger again.
void event_gc_release_dead(bool (*reached)(void* handle));

// Trigger the event object `handle` as `->> e` does (LRM 15.5.1): link it onto the NBA
// pending chain, whose drain fires it. The store-for-store twin of what
// ir/llvm/Events.cpp emits (emit_event_pend), for the one trigger that does not come
// from generated code: the collector clearing a weak reference a `wait` reads.
void event_pend(void* handle);

// Keep `e` alive for the rest of the run. The dump points at its trigger tick.
void event_keep(rt_event* e);

// Queue.cpp. Grow the ring, if it has to, so that it holds `need` elements.
void queue_reserve(rt_queue* h, uint64_t need, uint64_t stride, const rt_alloc_site* site);

// Containers.cpp. Default-constructs elements [first, count) of `buf`, rooting `buf`
// while constructing elements that allocate from the collector.
void elem_init_unpublished(const rt_elem_ops* o, uint8_t* buf, uint64_t first, uint64_t count);

// Hand what `src` owns to `dst`, which gives up what it had, and leave `src` empty. A
// nonblocking assignment commits this way: its value was deep-copied into `src` in the
// Active region, so the NBA region makes no second copy. Both containers changed, so both
// epochs advance, `dst`'s in `clear_handle`, which empties a container and frees its buffer.
template<typename Handle, typename Clear>
void move_contents(Handle* dst, Handle* src, Clear clear_handle) {
    if (dst == src) {
        return;
    }
    clear_handle(dst);
    const uint64_t dst_epoch = dst->epoch;
    const uint64_t src_epoch = src->epoch;
    // Modes belong to the variable, and every element of a moved container is new.
    constexpr bool kHasModes = requires { dst->modes; };
    rt_rand_modes* dst_modes = nullptr;
    rt_rand_modes* src_modes = nullptr;
    if constexpr (kHasModes) {
        dst_modes = dst->modes;
        src_modes = src->modes;
    }
    *dst       = *src;
    dst->epoch = dst_epoch;
    *src       = Handle{};
    src->epoch = src_epoch + 1;
    if constexpr (kHasModes) {
        dst->modes = dst_modes;
        src->modes = src_modes;
        if (src_modes != nullptr) {
            rt_rand_modes_truncate(src_modes, 0);
        }
    }
}

} // namespace rt_internal

// Defined in Io.cpp, set by rt_run in Scheduler.cpp.
extern int g_system_access;
