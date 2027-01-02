// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

// Clotho simulation runtime: native support routines linked into the JIT
// environment and called from JIT'd designs. Deliberately has no dependency on
// LLVM or the rest of the compiler — it is plain native code the design calls
// into. The interface is C so the codegen can reference it by a stable symbol.

#include <cstdint>

extern "C" {

// -- Interface classes (LRM 8.26) --

// One interface class that a class implements. A class descriptor points at an array of these,
// which an entry with a null `type` ends.
typedef struct rt_iface_entry {
    const void*        type;    // The address that identifies the interface class.
    const void*        table;   // The address that identifies its declaration and list of methods.
    const void* const* methods; // The bodies of its methods, in the interface's own order.
} rt_iface_entry;

// Whether interface class `type` is in `entries`.
int32_t rt_implements(const rt_iface_entry* entries, const void* type);

// The methods of the entry of `entries` with `table`, which there is.
const void* const* rt_iface_methods(const rt_iface_entry* entries, const void* table);

// -- $display / $write --
//
// One value argument of a display task. Each plane is a little-endian word array
// of ceil(width/64) words (LSW first); the codegen zero-extends the bits above
// `width`, so a plane never carries garbage past the operand width. This carries
// operands of any width, not only <= 64 bits.
typedef struct rt_arg {
    // Significant bit width of the value (0 for a string handle).
    uint32_t width;
    // Bit 0: the value is signed (drives %d sign-extension).
    // Bit 1: `val` carries an rt_string* directly (a %s string-object argument);
    //        the width/xz/z fields are meaningless (val is not a plane pointer).
    // Bit 2: the value is real — `val` points to one word holding an IEEE-754
    //        double bit pattern (shortreal is widened to double by the codegen)
    //        and xz / z are null; it renders via the %e / %f / %g family (LRM
    //        21.2, Table 21-2).
    // Bit 3: rt_monitor_emit leaves the argument out of its change detection: a bare
    //        $time / $stime / $realtime call, or a %p text, whose value another
    //        argument gives.
    // Bit 4: with bit 2, the real was a shortreal: only %u / %z tell it from a
    //        real, since they transfer the representation of the data (32 bits).
    uint32_t flags;
    // Value plane (definitely-1 bits), or an rt_string* / double-bits word per
    // the flags above.
    const uint64_t* val;
    // Unknown mask: bit set => the value bit is X or Z. Null for string / real.
    const uint64_t* xz;
    // High-impedance mask: bit set => the value bit is Z (implies the xz bit).
    // Null for string / real.
    const uint64_t* z;
} rt_arg;

// Format `fmt` with `argc` descriptors and write the result to descriptor
// `desc` — an MCD or FD (see the file-I/O block below). A format is the `fmt_len`
// bytes at `fmt`, here and in every function that takes one: a NUL character is
// one of them. $display / $write pass
// the standard-output MCD (bit 0). Specifiers follow LRM §21.2.1 (%d %h/%x %b
// %o %c %s %t %u %z and %%, with widths, %0 minimal form, and `-` left-justify);
// each except %% consumes the next descriptor. A %t descriptor carries a
// tick-valued time (see $timeformat below). The frontend validates specifiers
// at lower time; an invalid one reaching the runtime aborts. The codegen folds
// any trailing newline into `fmt`.
void rt_fwrite(int32_t desc, const char* fmt, uint32_t fmt_len, uint32_t argc, const rt_arg* argv);

// -- $strobe (LRM 21.2.2) --
//
// $strobe defers both evaluating its arguments and printing them to the
// Postponed region of the current time step, just before simulation time
// advances — unlike $display, which does both immediately. The codegen ramps
// (but never resumes) a per-call-site coroutine whose body holds the format
// args' evaluation, and queues its handle here; the backend resumes each
// queued handle once, at the settled-instant point (emit_active_run), which is
// where the deferred evaluation actually happens.

// Queue one $strobe invocation's ramped coroutine handle to run this instant's
// Postponed region.
void rt_strobe_pend(void* handle);

// Pop and return the next queued handle in FIFO order (so same-instant
// $strobe calls print in call order), or null once the queue is empty. Called
// in a loop from the Postponed region.
void* rt_strobe_pop(void);

// -- $monitor (LRM 21.2.2) --
//
// A single persistent monitor. rt_monitor_set registers its body's ramp function
// pointer and the record of the instance the body belongs to, which the ramp takes
// as its first argument (replacing any prior registration). Each settled instant
// the Postponed-region drain queries rt_monitor_active_ramp and, if non-null, ramps
// + resumes that body with rt_monitor_active_record, which renders its arguments
// and calls rt_monitor_emit — which prints only when the value of an argument
// changed since the last emit, ignoring the $time / $stime / $realtime arguments
// (rt_arg flags bit 3). $monitoroff maps to rt_monitor_off. $monitoron maps to
// rt_monitor_on, which returns the body to run at once for its immediate display.
void  rt_monitor_set(void* ramp, void* record);
void  rt_monitor_off(void);
void* rt_monitor_on(void);
void* rt_monitor_active_ramp(void);
void* rt_monitor_active_record(void);
void  rt_monitor_emit(int32_t desc, const char* fmt, uint32_t fmt_len, uint32_t argc, const rt_arg* argv);

// -- $timeformat / %t --
//
// The %t format specifier renders a time argument (passed in design ticks, i.e.
// the value scaled to the design's finest time unit) according to the format set
// by $timeformat (LRM §20.4.3). The runtime holds one global timeformat state.

// Seed the %t formatter at startup: `tick_fs` is the femtoseconds per design
// tick (so a tick argument converts to real time), and `default_units` is the
// smallest design time precision exponent. Installs the LRM default format
// (precision 0, empty suffix, field width 20).
void rt_timeformat_init(uint64_t tick_fs, int32_t default_units);

// $timeformat(units, precision, suffix, min_width): set the %t format. `units`
// and `precision` are 10^n-second exponents; `suffix` (length `suffix_len`) is
// appended after the number; `min_width` right-justifies the number + suffix.
void rt_timeformat_set(int32_t units, int32_t precision, const char* suffix, uint32_t suffix_len, int32_t min_width);

// -- Simulation control --
//
// $finish / $stop: end the simulation. LRM 1800-2023 §20.2 defines $stop as
// suspending simulation and $finish as exiting to the OS; it mandates no
// interactive mode. Clotho has no mechanism to resume a suspended run, so a
// suspend that can never resume is observationally identical to exit, and $stop
// is treated identically to $finish. Returns to its caller, which is a JIT'd
// body that then leaves through its own epilogue; the drain loop stops when it
// sees rt_finishing.
//
// Before exiting it prints the exit banner per LRM Table 20-1, selected by
// `arg` (0/1/2): 0 prints nothing, 1 prints "<banner> called at <time>", 2 adds
// a resource-usage line. `banner` is the compile-time "<file>:<line>: <task>"
// prefix; `now` is the current simulation time in design ticks. The banner goes
// to stderr (a simulator diagnostic, not design output; the LRM fixes its
// content but not the stream).
// Prints the banner, sets rt_finishing, and RETURNS: the JIT'd body that called
// it leaves through its own epilogue, so every frame down to the drain loop is
// released by its owner. It used to longjmp instead, which cannot work on
// Windows (longjmp there unwinds, and JIT'd frames carry no unwind data) and
// corrupted the heap elsewhere -- docs/design/cooperative-finish.md.
void rt_finish_coop(const char* banner, uint64_t now, int32_t arg);

// Non-zero once a $finish / $stop has been taken. The JIT loads this after
// resuming a process to leave the drain loop, the same way it loads
// rt_vcd_active to gate a touch. Generated code sets rt_finishing_stop after a
// $stop, which the loop over the final procedures tells from a $finish.
extern unsigned char    rt_finishing;
constexpr unsigned char rt_finishing_stop = 2;

// Queue a unique/priority case violation report for the Observed region (LRM
// 12.4.2 / 12.5.3, 4.4.2.4). The report is not emitted at the point of
// execution (the Active region) but recorded and flushed by rt_observed_flush
// once the instant settles. `banner` is the compile-time "<file>:<line>: "
// prefix (static lifetime); `now` is the simulation time of the violation, in
// design ticks; `kind` selects the message: 0 = no case item matched (priority
// or unique, no default), 1 = more than one case item matched (unique /
// unique0 overlap). `gen` is the executing thread's report generation counter (null
// when nothing can flush the report): the report is dropped at the flush if the
// counter has moved on since (LRM 12.4.2.1).
void rt_observed_case_violation(const char* banner, uint64_t now, int32_t kind, const uint64_t* gen);

// A report generation counter for a fork child, and its release when the child ends
// (its pending reports then mature, as nothing can flush them).
uint64_t* rt_gen_cell_alloc(void);
void      rt_gen_cell_free(uint64_t* cell);

// Mature and clear the Observed-region reports queued this instant: unique /
// priority violations, then observed deferred assertions. Called by the sim loop
// at the settled point (between the NBA-settle and Postponed regions). A no-op
// when nothing is queued.
void rt_observed_flush(void);

// The `level` of rt_severity and rt_defer_report, numbered as ir::Severity.
typedef enum rt_severity_level {
    RT_SEVERITY_INFO    = 0,
    RT_SEVERITY_WARNING = 1,
    RT_SEVERITY_ERROR   = 2,
    RT_SEVERITY_FATAL   = 3, // the one level that changes how the run ends
    RT_SEVERITY_COVER   = 4, // no report: files a cover site's counts
} rt_severity_level;

// Report a severity system task ($info / $warning / $error / $fatal, LRM 20.10)
// or an immediate-assertion default failure (LRM 16.3). Renders the $display-
// style message (`fmt` + `argc` `argv`, empty for a bare `$error;`) and writes one
// line to stderr, then returns:
//
//     <LABEL>: <banner> at <time>[: <message>]
//
// `level` is an rt_severity_level; it
// selects LABEL, and a fatal also makes the run end with exit status 1
// (rt_run). The banner is "<file>:<line>: <scope>": the call's location and the
// hierarchical name of the scope it is made in, both of which LRM 20.10 requires
// the report to carry (an empty banner drops the prefix). It arrives in three
// pieces and is joined here, when the report is issued, so that nothing is built
// at a call site that does not report: `banner` is the compile-time text before
// the scope's instance path, `path` the instance's path (a borrowed string this
// reads and never keeps; null for a banner that is all text) and `tail` the
// compile-time text after it (the generate blocks, subroutine and named blocks of
// the scope; null for none). `<time>` is the simulation time, written as the
// $finish banner writes it. ": <message>" is left out when the message is empty.
// $fatal's termination is a separate rt_finish_coop the caller emits after this
// report.
void rt_severity(int32_t                 level,
                 const char*             banner,
                 const struct rt_string* path,
                 const char*             tail,
                 const char*             fmt,
                 uint32_t                fmt_len,
                 uint32_t                argc,
                 const rt_arg*           argv);

// Queue a deferred immediate assertion report (LRM 16.4) for maturation in the
// Observed (`is_final` == 0) or Postponed (`is_final` != 0) region. The message
// is rendered now (arguments sampled at the Active-region execution point);
// `level` is the ir::Severity label, `banner` / `path` / `tail` the banner pieces
// of rt_severity, whose line this queues. The time it carries is the instant the
// assertion executed, which is the instant it matures in.
// `gen` is the owning process's generation-counter address and `gen_val` its
// value at queue time: at maturation the report fires only if `*gen` still
// equals `gen_val`, i.e. the process has not re-activated (flushed) since.
void rt_defer_report(int32_t                 level,
                     uint64_t                is_final,
                     const void*             gen,
                     uint64_t                gen_val,
                     const char*             banner,
                     const struct rt_string* path,
                     const char*             tail,
                     const char*             fmt,
                     uint32_t                fmt_len,
                     uint32_t                argc,
                     const rt_arg*           argv);

// Mature and clear the queued final deferred assertion reports. Called by the sim
// loop at the Postponed point.
void rt_defer_flush_final(void);

// What kind of indexing an instrumented access performs. Selects the wording of
// the report and nothing else; the check is the same shape in every case.
typedef enum rt_bounds_what {
    // Element index into an unpacked array of any kind (LRM 7.4.5).
    RT_BOUNDS_ELEMENT = 0,
    // Single-bit select of a packed vector (LRM 11.5.1).
    RT_BOUNDS_BIT = 1,
    // Indexed part-select `[i +: w]` / `[i -: w]` of a packed vector, which can
    // straddle the boundary and be only partially out of range (LRM 11.5.1).
    RT_BOUNDS_PART = 2,
    // Character index into a string (LRM 6.16.2 / 6.16.3).
    RT_BOUNDS_CHAR = 3,
    // Index argument of a queue method: insert / delete
    // (LRM 7.10.2.2 - 7.10.2.3).
    RT_BOUNDS_QUEUE_OP = 4,
    // pop_front / pop_back on an empty queue (LRM 7.10.2.4 - 7.10.2.5). No
    // index and no bound: the report is the fact itself.
    RT_BOUNDS_EMPTY_POP = 5,
    // Associative-array index that is or contains x or z (LRM 7.8.4 / 7.8.5):
    // invalid outright, not merely out of some range, so (like
    // RT_BOUNDS_EMPTY_POP) there is no bound to report -- x/z is the whole
    // finding.
    RT_BOUNDS_ASSOC_KEY = 6,
} rt_bounds_what;

// The source position of an expression or statement, emitted by the backend as a
// constant global.
typedef struct rt_loc {
    // "<file>:<line>:<col>", or "<unknown>".
    const char* where;
    // The source line it starts on, verbatim and without its newline, for the
    // snippet under a message. Empty when unavailable.
    const char* line;
    // 1-based line and column of the first character; 0 when unknown.
    int32_t line_no;
    int32_t column;
    // 1-based column one past the last character, so the carets span
    // [column, end_column). At or below `column` when no extent was recorded,
    // which draws a single caret.
    int32_t end_column;
} rt_loc;

// One instrumented access, emitted by the backend as a constant global beside
// the code that reports it. Everything here is compile-time; the index, the
// runtime extent, the direction and the time travel as arguments. Its address
// is stable for the run, so it also keys the per-site repeat cap.
//
// It carries TWO positions. The index expression is the primary one -- it is
// the thing that holds the wrong value, so it gets the location line and the
// caret. The indexed expression is secondary, underlined on the same snippet
// line when it shares it, because `q[i]` and `mem[i]` in one statement are told
// apart by which array is named, not by the index.
typedef struct rt_bounds_site {
    const rt_loc* index;
    // The expression being indexed, underlined on the snippet only when it
    // starts on `index`'s line. A site with no index of its own (an empty-queue
    // pop) passes the same position twice.
    const rt_loc* access;
    // What was indexed: an array's hierarchical name, or "<local>" for a frame
    // local (the backend has no name for one).
    const char* name;
    // An rt_bounds_what.
    int32_t what;
    // The declared bounds [left:right], as written. Meaningful only when the
    // report carries no runtime extent (see `extent` on rt_bounds_report): a
    // dynamic array, queue or string is bounded by its current size instead.
    int32_t left;
    int32_t right;
    // Selected width, for RT_BOUNDS_PART; 1 everywhere else.
    int32_t width;
} rt_bounds_site;

// Report an access whose index missed the bounds of what it indexed, found by
// `--sanitize=bounds`. Not an LRM event: the access still behaves exactly as
// the LRM says (7.4.5 / Table 7-1 for an array element, 11.5.1 for a packed
// select, 6.16.2-6.16.3 for a string character), and this only makes that
// silent outcome audible. Non-fatal — it prints and returns, so the design
// keeps running with unchanged semantics.
//
// `index` is the index as the design wrote it, in the indexed object's own
// coordinates and with its own signedness, so an index below the low bound
// reads as the negative it is. `extent` is the current size of a runtime-sized
// object (dynamic array, queue, string) and the bound is then [0, extent);
// pass -1 for a statically bounded one, whose bounds are in the site record.
// `flags` is a mask: bit 0 set = write, clear = read; bit 1 set = the index
// carried x/z bits, in which case `index` means nothing and is reported as x;
// bit 2 set = only part of a part-select fell outside. `now` is the simulation
// time in design ticks.
//
// Repeats are capped per site: a bad index inside an always block re-fires on
// every activation, and the first reports carry all the information the rest
// would bury.
void rt_bounds_report(const rt_bounds_site* site, int64_t index, int64_t extent, uint32_t flags,
                      uint64_t now);

// -- Runtime-offset bit / part select of a very wide vector (LRM 11.5.1) --

// Read (rt_wide_sel) or write (rt_wide_ins) the `n` bits at storage bit offset
// `off` of a `width`-bit slot, clamped to the container [base, base+cwidth) the
// select sits in. The planes a call has are told by its pointers: a non-null
// `may` is the packed 4-state layout (must in bits [0,width), may in
// [width,2*width) of `mm`), a null one a 2-state slot of `width` value bits; a
// non-null `z` is the slot's separate `width`-bit z field, a null one a slot
// without it. `unknown` marks an x/z index, which 11.5.1 makes wholly out of
// range: the read is all-x and the write a no-op. Bits outside the container read
// x (2-state: 0) and are never written. The container is also clamped to the
// vector [0, width): a nested select whose enclosing select is out of range
// passes a container outside it, and no bit outside the slot is ever read or
// written, whatever `base` and `off` are (both are any i64).
//
// The selection's own planes are little-endian word buffers of ceil(n/64) words,
// matching the in-memory layout of an i(n), so the JIT spills / reloads them
// directly; a plane the slot lacks has no buffer. Storage planes are the same
// layout at `width` / 2*`width` bits.
//
// These work one 64-bit word of the selection at a time instead of shifting the
// whole vector, which is what keeps a dynamic select on a 65 Kbit vector from
// taking O(width^2) JIT time (see the comment on the definitions).
void rt_wide_sel(const void* mm,
                 const void* z,
                 uint32_t    width,
                 int64_t     base,
                 uint32_t    cwidth,
                 int64_t     off,
                 uint32_t    n,
                 uint32_t    unknown,
                 uint64_t*   out_must,
                 uint64_t*   out_may,
                 uint64_t*   out_z);
void rt_wide_ins(void*           mm,
                 void*           z,
                 uint32_t        width,
                 int64_t         base,
                 uint32_t        cwidth,
                 int64_t         off,
                 uint32_t        n,
                 uint32_t        unknown,
                 const uint64_t* must,
                 const uint64_t* may,
                 const uint64_t* z_bits);
// Performs one nonblocking update of a very wide value: writes the bits of `staged` that `mask`
// selects, or all if it is null, to `live`, and returns 1 if one of them changed, else 0. The value
// has `planes` planes of `width` bits, one after another, and `mask` applies to each. Generated
// code that merges and compares it as one integer compiles in more than linear time. `staged` and
// `mask` need no alignment. Bits above the value have no meaning in either and are kept in `live`.
uint32_t rt_wide_update(void* live, const void* staged, const void* mask, uint32_t width, uint32_t planes);

// -- Multiply, divide and modulo of very wide integers --

// out = a * b (rt_wide_mul), a / b (rt_wide_udiv, rt_wide_sdiv) or a % b (rt_wide_umod,
// rt_wide_smod) of two `width`-bit values. The backend calls these for an operand wider
// than `wide_arith_bits` (128), where LLVM's own lowering is a bit-serial divide and a
// multiply whose compile time grows as width^2.
//
// `out`, `a` and `b` are little-endian arrays of ceil(width / 64) words, the in-memory
// layout of an i(width), with the bits above `width` zero in both operands and in the
// result. `out` overlaps neither operand; `a` and `b` may be one buffer.
//
// The result is what the LLVM operation at that width gives: wrapped modulo 2^width, with
// the `s` forms reading two's complement, the quotient truncated toward zero and the
// remainder taking the dividend's sign. A multiply needs no signed form, since the low
// `width` bits of the product are the same either way. The 2-state divide rules hold: a
// zero divisor gives 0, and the signed MIN / -1 wraps (quotient MIN, remainder 0). A
// 4-state divide treats x and a zero divisor in generated code, so never passes one here.
void rt_wide_mul(uint64_t* out, const uint64_t* a, const uint64_t* b, uint32_t width);
void rt_wide_udiv(uint64_t* out, const uint64_t* a, const uint64_t* b, uint32_t width);
void rt_wide_sdiv(uint64_t* out, const uint64_t* a, const uint64_t* b, uint32_t width);
void rt_wide_umod(uint64_t* out, const uint64_t* a, const uint64_t* b, uint32_t width);
void rt_wide_smod(uint64_t* out, const uint64_t* a, const uint64_t* b, uint32_t width);

// -- Power (LRM 11.4.3) --

// What rt_pow is told about the operands' signs.
typedef enum rt_pow_flags {
    RT_POW_BASE_SIGNED = 1u << 0, // -1 ** n is -1 for an odd n, 1 for an even one
    RT_POW_EXP_SIGNED  = 1u << 1, // an exponent with its top bit set is negative
} rt_pow_flags;

// out = base ** exp of two definite operands, per Table 11-4, wrapped at `width`. `base`
// and `out` are `width` bits, `exp` is `exp_width` bits, all little-endian arrays of whole
// 64-bit words with the bits above the width zero; `out` is neither of the others.
//
// Returns nonzero when the result is x: a zero base with a negative exponent. `out` is 0
// then, which is what a 2-state result makes of an x. The caller handles x and z bits in
// an operand (the result is all x) and never passes one: the routine takes values.
//
// The exponent is self-determined and is read as unsigned unless `RT_POW_EXP_SIGNED`; the
// product of a negative base needs no sign, since the low `width` bits of a product are
// the same either way. A wide base multiplies as rt_wide_mul does.
uint32_t rt_pow(uint64_t* out, const uint64_t* base, const uint64_t* exp, uint32_t width,
                uint32_t exp_width, uint32_t flags);

// -- Null class-handle dereference (LRM 8.4) --

// The site of one guarded class-handle use — a property dereference or a virtual
// dispatch — emitted by the backend as a constant global beside the guard.
// What kind of handle was null, which decides the wording: a class handle is
// constructed with `new`, a virtual interface is bound to an elaborated instance,
// so the same report would misdirect for the other.
typedef enum rt_null_kind {
    RT_NULL_CLASS      = 0,
    RT_NULL_IFACE      = 1,
    RT_NULL_COVERGROUP = 2,
} rt_null_kind;

// Nothing about a null handle is dynamic except the simulation time, so the whole
// record is compile-time.
typedef struct rt_null_site {
    // The handle expression.
    const rt_loc* loc;
    // An rt_null_kind.
    int32_t kind;
} rt_null_site;

// Reaching a non-static property, or dispatching a virtual method, through a
// class handle that holds no object. LRM 8.4 calls such an access illegal,
// leaves its result indeterminate, and lets an implementation issue an error;
// the only other outcome available here is a load from address zero, which
// faults with nothing attributing it to the design. So this prints a located
// diagnostic and ends the simulation with a nonzero status. Never returns.
[[noreturn]] void rt_null_handle(const rt_null_site* site, uint64_t now);

// A thread that may not reach a statement that schedules an event (LRM 13.4.4): what the
// design names around each call such a thread makes.
typedef struct rt_caller {
    // What the thread is, as "a continuous assignment".
    const char* name;
    // Only a `fork` is an error for it.
    uint32_t forks_only;
} rt_caller;

// Name the running thread `caller`, null for one that may schedule, and return what it was
// named. rt_wheel_init names it null.
const rt_caller* rt_caller_swap(struct rt_wheel* wheel, const rt_caller* caller);

// Ahead of a statement at `site` that schedules an event, a `fork` when `is_fork` is 1: ends
// the run with a located fatal if the running thread may not reach it, before anything is
// scheduled.
void rt_schedule_check(struct rt_wheel* wheel, const rt_loc* site, uint32_t is_fork);

// A 2-state divide or modulo by zero, found by `--sanitize=divzero`. LRM 11.4.3 makes
// the result x, which a 2-state result makes 0 (LRM 6.3.1): the operation still gives 0
// and this only makes that silent outcome audible. Non-fatal. Like rt_bounds_report it
// goes quiet after a few reports from one `site`.
void rt_divzero_report(const rt_loc* site, uint64_t now);

// --sanitize=bounds: an array query function whose run-time dimension number selects an
// associative dimension without an integral index (LRM 20.7). The query gives x.
void rt_query_dim_report(const rt_loc* site, uint64_t now);

// A 4-state value whose planes break the encoding's invariants (must & ~may == 0,
// z only on unknown bits), caught by a check generated only under
// CLOTHO_EXTRA_ASSERTS. A Clotho bug, not the design's: prints a located internal
// error and ends the simulation with a nonzero status. Never returns.
[[noreturn]] void rt_encoding_violation(const rt_loc* site, uint64_t now);

// A value the x/z analysis claims never carries x (`planes` bit 0) or never carries
// z (bit 1) holds one, caught by the x/z audit (SimulationConfig::xz_audit). `inst`
// names the instruction that computed it. A Clotho bug, not the design's: the
// analysis is unsound there, and every storage fact derived from it is suspect.
// Prints a located internal error and ends the simulation with a nonzero status.
// Never returns.
[[noreturn]] void rt_xz_audit_violation(const rt_loc* site, const char* inst, uint32_t planes, uint64_t now);

// -- A `ref` whose actual's container was restructured under it (LRM 13.5.2) --

// The site of one guarded `ref` dereference, emitted by the backend as a
// constant global beside the check. Everything except the two epoch values is
// compile-time.
typedef struct rt_ref_site {
    // The dereference.
    const rt_loc* loc;
    // Declared name of the `ref` formal, for the diagnostic text. Never null.
    //
    // No container name: which container went stale is answered by the epoch
    // pointer the guard was checking, through rt_ref_names below, rather than
    // recorded per call site.
    const char* formal;
} rt_ref_site;

// One container's relocation epoch and the name it was declared under.
typedef struct rt_container_name {
    const void* epoch;
    const char* name;
} rt_container_name;

// Register the design's epoch-to-name table, once, before it runs. The backend
// emits one entry per container whose handle sits at a statically known address
// (a module-scope signal, or a local hoisted into design state), which is exactly
// the set whose name a report could ever state: a container inside a class body,
// or inside another container's buffer, has no fixed address to key on and is
// reported without a name rather than under a guessed one.
//
// Consulted only from a staleness report, so the lookup is a linear scan rather
// than an index that would have to be built during startup.
void rt_ref_names(const rt_container_name* table, uint64_t count);

// Dereferencing a `ref` formal whose actual was an element of a container that
// has since been restructured (a push, an insert, a delete, a resize, a whole
// -value assignment, a move with the element it is inside). The interior pointer the ref holds no longer names
// that element, and may point outside the buffer entirely, so LRM 13.5.2's
// "the formal refers to the actual" no longer holds.
//
// The LRM does not define this case. Rather than dereference the stale pointer,
// Clotho reports it: prints a located diagnostic naming the formal, the
// container and both epochs, and ends the simulation with a nonzero status.
// `--loose-stale-ref` downgrades it to a once-per-site warning and returns,
// which is the escape hatch for a design that relies on the stale-pointer
// behaviour.
//
// `epoch` is the pointer the guard was watching; the report resolves it to the
// container's declared name through the rt_ref_names table. Passing it costs
// nothing at the call that formed the ref — it is already live here, on a path
// taken once per run at most.
void rt_ref_stale(const rt_ref_site* site, const void* epoch, uint64_t expect, uint64_t actual,
                  uint64_t now);

// A ref's expected epoch ahead of its container's. Epochs are monotone and only
// ever advance, so this is unreachable without a codegen bug in the epoch
// plumbing itself. Aborts unconditionally — `--loose-stale-ref` does not apply,
// because the invariant being violated is Clotho's, not the design's.
[[noreturn]] void rt_ref_epoch_regress(const rt_ref_site* site, const void* epoch,
                                       uint64_t expect, uint64_t actual, uint64_t now);

// One level of the witness chain a `ref` to a place inside a container's heap
// buffer carries: the container's relocation epoch and its value when the ref
// was formed. The levels are outermost first, because level n's epoch lives in
// level n-1's buffer and may be read only once level n-1 is known current; a
// level whose `epoch` is null ends the chain.
typedef struct rt_ref_witness {
    const uint64_t* epoch;
    uint64_t        expect;
} rt_ref_witness;

// The slow path of the guard in front of every dereference of a `ref` formal,
// reached when the outermost level no longer matches or there is a deeper level
// to check. Walks the chain outermost first and stops at the first level that
// moved: rt_ref_epoch_regress for an epoch below the expected one, otherwise
// rt_ref_stale, which in warn mode returns. `wheel` supplies the time a report
// stamps.
void rt_ref_check(const rt_ref_site* site, const rt_ref_witness* chain, const void* wheel);

// 1 if a level of the chain is no longer current. Reports nothing of it: an `attempt` body is
// left instead. An epoch that ran backwards ends the run, as in rt_ref_check.
int rt_ref_moved(const rt_ref_site* site, const rt_ref_witness* chain, const void* wheel);

// -- Tagged-union member access inconsistent with the current tag (LRM 11.9) --

// The site of one guarded tagged-union member access, emitted by the backend as
// a constant global beside the guard. Everything except the tag the union
// actually held is compile-time.
typedef struct rt_tagged_site {
    // The member access.
    const rt_loc* loc;
    // Name of the member the design reached for.
    const char* member;
    // Every member name, indexed by tag value, so the report can name the tag the
    // union actually holds.
    const char* const* names;
    // Length of each entry of `names`, same order.
    const uint32_t* name_lens;
    // Number of entries in `names` / `name_lens`.
    uint32_t count;
    // 1 when the access was an assignment, 0 for a read.
    uint32_t is_write;
} rt_tagged_site;

// Reading or assigning a tagged-union member that the current tag does not
// select. LRM 11.9: "Members of tagged unions can be read or assigned using the
// usual dot notation. Such accesses are completely type-checked ... An attempt to
// read or assign a value whose type is inconsistent with the tag results in a
// run-time error." `tag` is the value the tag held; `tag_unknown` is 1 when it
// carried x/z (LRM 11.9 leaves an uninitialized tagged union's tag bits
// undefined), in which case `tag` is meaningless. Prints a located diagnostic and
// ends the simulation with a nonzero status. Never returns.
[[noreturn]] void rt_tagged_access(const rt_tagged_site* site, uint64_t tag, uint32_t tag_unknown,
                                   uint64_t now);

// -- Checked heap allocation --
//
// Every heap buffer a design's containers need (dynamic arrays, queues, strings)
// comes from rt_alloc_checked. Three failures used to be silent: a size computed
// by wrapping multiplication (an element count times a stride), a `new[n]` whose
// n arrived zero-extended so a negative count became a huge one, and a malloc
// that simply returned null. All three produced a small-or-null buffer the
// caller then wrote past. They are now diagnosed at the point of allocation.

// Where an allocation came from, emitted by the backend as a constant global
// beside the call it guards. Everything here is compile-time; only the size and
// the simulation time are dynamic.
typedef struct rt_alloc_site {
    // The statement that allocates.
    const rt_loc* loc;
    // What is being allocated, as the diagnostic's noun: "dynamic array",
    // "queue", "string", ... Never null.
    const char* what;
    // Declared name of the container the operation works on, for a report that names
    // it (a bounded-queue overflow); null when the site has none.
    const char* name;
} rt_alloc_site;

// The runtime's one heap allocation. Returns `size` bytes, null for a zero-byte
// request (every caller treats null-and-empty as "no buffer"), and never returns
// on failure: an allocation the system refuses ends the simulation with a
// located fatal rather than handing back a null the caller would write through.
// `now` is the simulation time in design ticks, for the report only.
//
// There is deliberately no byte ceiling beyond what size_t can express: a design
// that legitimately wants a huge array should get it if the machine has it.
void* rt_alloc_checked(uint64_t size, const rt_alloc_site* site, uint64_t now);

// `count` elements of `stride` bytes as a byte total, formed with a checked
// multiply -- an element count that overflows size_t is reported as the overflow
// it is, instead of wrapping to a small number the caller then sizes a buffer
// from and writes `count` elements into. Never returns on overflow. Split out
// from rt_alloc_elems_checked for the caller that needs the total before it
// knows whether it will allocate at all (a short string builds in stack
// scratch).
uint64_t rt_alloc_elems_size(uint64_t count, uint64_t stride, const rt_alloc_site* site,
                             uint64_t now);

// `count` elements of `stride` bytes: rt_alloc_elems_size then rt_alloc_checked.
void* rt_alloc_elems_checked(uint64_t count, uint64_t stride, const rt_alloc_site* site,
                             uint64_t now);

// `count` ZEROED elements of `stride` bytes: the same checked multiply and the
// same located fatal as rt_alloc_elems_checked, but calloc rather than malloc.
// For a large request the allocator serves calloc from a fresh anonymous
// mapping, whose pages are already zero and materialize on first touch -- so a
// design that asks for a big array of zero-initialized elements pays for the
// pages it writes rather than for all of them. Writing the zeros eagerly is
// what turns an oversized request the kernel happened to grant into an
// out-of-memory kill of the whole process instead of a diagnosed refusal.
void* rt_zalloc_elems_checked(uint64_t count, uint64_t stride, const rt_alloc_site* site,
                              uint64_t now);

// `new[n]` with a negative n. LRM 7.5.1 gives a dynamic array a size of type
// int, and no meaning to a negative one; clotho refuses rather than reinterpret
// the bits as a 4-billion-element request. Never returns.
//
// The count crosses the ABI as int64_t, so a design writing a 64-bit UNSIGNED
// count of 2^63 or more lands here too and is reported as the negative those
// bits spell. Both are refused, only the wording differs, and the smallest such
// request is eight exabytes of elements -- not worth a second ABI bit to tell
// apart. Every narrower unsigned count zero-extends and is unambiguous.
[[noreturn]] void rt_alloc_negative(int64_t n, const rt_alloc_site* site, uint64_t now);

// Simulation time for a cold diagnostic path, in design ticks. Reads the wheel
// rt_sim_run is currently driving, so an allocation failure can report a time
// without every allocating entry point carrying one across the ABI. Zero outside
// a run (a constant-folding or teardown allocation has no meaningful time).
uint64_t rt_diag_now(void);

// Drive one simulation: run `drain` (the event loop), then `finals` (the
// `final` blocks, LRM 9.2.3). `drain` returns normally whether it ran out of
// work, a $finish stopped it or the stop time was reached, so the finals run on
// all three paths.
//
// Two things end the drain from outside the design, both at a time-step
// boundary (rt_wheel_advance): the stop time rt_run armed, which ends the run
// as a $finish at that instant would, and SIGINT, which is caught for exactly
// the span of the drain and which ends it WITHOUT running the finals. Either
// way the dump and every open file are flushed before this returns, and rt_run
// reports how the run ended.
void rt_sim_run(void* state, void* wheel, void (*drain)(void*, void*), void (*finals)(void*, void*));

// How the host arms a run of the design (rt_run). Read once, before the design
// starts; nothing in it outlives that run.
typedef struct rt_run_config {
    // The plusargs (LRM 21.6), each without its leading `+`, in command-line
    // order. Copied, so the strings need not outlive rt_run.
    const char* const* plusargs;
    const uint32_t*    plusarg_lens;
    uint32_t           plusarg_count;
    // The $system access tier (0 = off, 1 = const, 2 = full). The runtime
    // backstop behind the compile-time --allow-system gate: a rt_system call
    // reached with the tier off aborts instead of running a shell.
    int32_t system_access;
    // Nonzero downgrades rt_ref_stale to a once-per-site warning that returns
    // (--loose-stale-ref); zero leaves it fatal. rt_ref_epoch_regress aborts in
    // either mode.
    int32_t loose_stale_ref;
    // Nonzero stops the run once every event at or before `stop_fs`
    // femtoseconds has run (--stop-time): it prints "clotho: stopped at
    // --stop-time <time>" and runs the finals, exactly as a $finish at that
    // instant would. The design's ticks are `tick_fs` femtoseconds, and a stop
    // time between two of them rounds UP to the next tick. Nothing is printed
    // when the design ends first.
    int32_t  has_stop_time;
    uint64_t stop_fs;
    uint64_t tick_fs;
    // Called with `step_hook_arg` at every boundary between two time steps that
    // the run goes on past (rt_wheel_advance): every region of the step that
    // settled is drained and no timer of the next has fired. The JIT swaps code
    // here (docs/design/TIERING.md); null calls nothing.
    void (*step_hook)(void*);
    void* step_hook_arg;
} rt_run_config;

// Run a compiled design: arm the runtime from `config`, call `design_main` (the
// backend's `clotho_main`), and return the process exit status. That is 1 after
// a $fatal (LRM 20.10 "terminates the simulation with an error code"), 130
// after SIGINT, otherwise 0: a $finish of any level, $error, $warning and a
// failed assertion do not change it. The one host-side entry, shared by the JIT
// and a linked executable, so the two cannot arm a run differently.
int32_t rt_run(const rt_run_config* config, int32_t (*design_main)(void));

// Parse a --stop-time value (`len` bytes at `text`): an integer and a unit with
// nothing between them, as `100ns` or `5us`. Returns 1 and sets *femtoseconds,
// or returns 0 and writes "invalid --stop-time '<text>': <why>" to `error`
// (NUL-terminated, cut to `cap` bytes) for a missing or unknown unit, a zero
// time, or one that does not fit in 64 bits of femtoseconds. Shared by `clotho
// run` and an executable's command line, so the two accept the same times.
int32_t rt_parse_stop_time(const char* text, uint64_t len, uint64_t* femtoseconds, char* error, uint64_t cap);

// What an executable's main needs to know about the design it runs, beyond the
// entry: the backend emits one as the constant `clotho_design` beside
// `clotho_main`. Settings `clotho build` was given that a run cannot change.
typedef struct rt_design {
    // The design's tick in femtoseconds (rt_run_config::tick_fs).
    uint64_t tick_fs;
    // The --allow-system tier the design was compiled with
    // (rt_run_config::system_access).
    int32_t system_access;
    // The first top-level instance, for the executable's --help and --version.
    const char* top;
} rt_design;

// -- File I/O (LRM 1800-2023 §21.3) --
//
// A file descriptor is a 32-bit integer the design stores in its own variables.
// Two kinds are distinguished by bit 31:
//   * MCD (multi-channel descriptor), bit 31 clear: bits 0..30 form a channel
//     mask, one bit per open file, and a write goes to every set channel at
//     once. Bit 0 is the preopened standard output. Returned by the one-argument
//     $fopen(name), which opens for writing.
//   * FD (single file descriptor), bit 31 set: 0x8000_0000 | index of one
//     stream. Indices 0/1/2 are the preopened stdin/stdout/stderr. Returned by
//     the two-argument $fopen(name, mode); the read routines require this kind.
// $fopen returns 0 on failure (or when no MCD channel is free).

// $fopen(name): open `name` for writing and return a fresh MCD, or 0 on failure.
// `name_buf`/`name_len` carry the path; `name_fwd` != 0 marks natural byte order
// (a dynamic string), 0 a reversed packed-ASCII vector (as $readmem / $dumpfile).
int32_t rt_fopen_mcd(const char* name_buf, uint32_t name_len, int32_t name_fwd);

// $fopen(name, mode): open `name` with C stdio mode string `mode` and return a
// fresh FD, or 0 on failure. Each of name / mode may be a packed-ASCII vector
// (fwd 0) or a dynamic string (fwd != 0, natural order); `mode` is passed
// straight to fopen, so SV mode strings ("r", "w", "a", "r+b", ...) map directly.
int32_t rt_fopen_fd(const char* name_buf, uint32_t name_len, int32_t name_fwd, const char* mode_buf,
                    uint32_t mode_len, int32_t mode_fwd);

// $fclose(desc): close every stream the descriptor names (all set MCD channels,
// or the one FD). The preopened standard streams are never closed.
void rt_fclose(int32_t desc);

// $system(cmd): run `cmd` as a shell command via the C system(), returning its
// raw int (a POSIX wait-status) (LRM §20.17.1). `has_arg` == 0 is the no-arg
// $system(), which calls system(NULL) (returns nonzero if a shell exists) and
// ignores `cmd`. `cmd` may be a packed-ASCII vector (fwd 0) or a dynamic string
// (fwd != 0), like $fopen. Aborts loudly if the access tier is off — a backstop
// behind the compile-time --allow-system gate, which normally prevents this
// call from being emitted at all.
int32_t rt_system(const char* cmd_buf, uint32_t cmd_len, int32_t cmd_fwd, int32_t has_arg);

// The file read / positioning functions require an FD (a stream), not an MCD.
// Each behaves as its C stdio analog, on every platform (Stream, RuntimeInternal.h).

// $fgetc(fd): read one byte, or -1 (EOF) on end of file / error.
int32_t rt_fgetc(int32_t fd);

// $ungetc(c, fd): push `c` back so the next read returns it; -> c, or -1.
int32_t rt_ungetc(int32_t c, int32_t fd);

// $feof(fd): nonzero once the stream has hit end of file.
int32_t rt_feof(int32_t fd);

// $ftell(fd): current byte offset from the start, or -1 on error.
int32_t rt_ftell(int32_t fd);

// $fseek(fd, offset, operation): reposition the stream. `operation` 0/1/2 selects
// SEEK_SET / SEEK_CUR / SEEK_END. -> 0 on success, -1 on failure.
int32_t rt_fseek(int32_t fd, int32_t offset, int32_t operation);

// $rewind(fd): seek to the start; -> 0.
int32_t rt_rewind(int32_t fd);

// $fgets(str, fd): read a line into the packed vector `str`, whose must|may plane
// is at `mm` (2*`width` bits) and z plane at `z` (`width` bits). Reads up to
// `width`/8 characters, stopping after a newline or at EOF. The characters are
// stored right-justified (byte 0 = last character), the high bytes and the z
// plane are cleared. -> the character count, or 0 on EOF / error. `width` must be
// a multiple of 8. `flags` bit0: `mm` is a narrow 2-state slot holding the bare
// iW value — only `width` bits are written and `z` is null.
int32_t rt_fgets(uint8_t* mm, uint8_t* z, uint32_t width, int32_t fd, uint32_t flags);

// What a format string that only exists at RUN TIME needs from its call site,
// and a compile-time one does not. LRM §21.3.3 exempts $sformat / $sformatf from
// the literal-format rule ("The only exception is $sformat, whose second
// argument can be an expression of string data type"), so their format text may
// first exist as an rt_string. With a literal format the frontend resolves
// everything call-site-dependent at lower time -- lower/SystemTasks.cpp's
// append_format_literal splices %m / %l, lower/Assign.cpp's scale_to_ticks pre-scales a %t operand,
// build_format picks each argument's conversion -- and none of it reaches here.
// A runtime format leaves all of it to the renderer, which needs these facts.
//
// Null selects the compile-time path: `fmt` then carries nothing the frontend
// left behind, so the renderer takes no extra branch and the descriptors are
// already conversion-matched.
typedef struct rt_fmt_dyn {
    // Design ticks per the calling module's time unit: the multiplier
    // lower/Assign.cpp's scale_to_ticks would have applied to a %t operand (LRM
    // §20.4.3). 1 when the two coincide.
    uint64_t time_mul;
    // The $sformat / $sformatf statement, so a report about the format's own
    // contents can point at the call rather than at the renderer.
    const rt_alloc_site* site;
} rt_fmt_dyn;

// $sformat / $swrite (LRM §21.3.3): format `fmt` with `argc` descriptors (as
// rt_fwrite) and store the result into the destination string variable, whose
// must|may plane is at `mm` (2*`width` bits) and z plane at `z` (`width` bits).
// Stored right-justified; an oversized result keeps its low bytes. `width` must be
// a multiple of 8. `flags` as rt_fgets. `dyn` non-null when `fmt` came from a
// runtime string expression.
void rt_sformat(uint8_t*          mm,
                uint8_t*          z,
                uint32_t          width,
                const char*       fmt,
                uint32_t          fmt_len,
                uint32_t          argc,
                const rt_arg*     argv,
                uint32_t          flags,
                const rt_fmt_dyn* dyn);

// $sformatf / $sformat into a string-object destination: format as rt_fwrite
// and assign the result to the rt_string at `dst` (declared below). `site`
// locates the format call for an allocation-failure report. `dyn` as rt_sformat.
struct rt_string;
void rt_sformat_str(struct rt_string*    dst,
                    const char*          fmt,
                    uint32_t             fmt_len,
                    uint32_t             argc,
                    const rt_arg*        argv,
                    const rt_alloc_site* site,
                    const rt_fmt_dyn*    dyn,
                    uint32_t             keep_nul);
// `keep_nul` != 0 says `dst` carries text to an array of byte; otherwise it is a
// string value, which holds no NUL (LRM 6.16).

// $fgets(str, fd) into a `string` destination: a line is read (stopping after a
// newline, at EOF, or after `limit` characters unless that is 0) and assigned to `dst`.
// -> the character count, or 0 on EOF / error, in which case `dst` is left
// unchanged (matches rt_fgets's packed-vector behavior on a 0-byte read).
// `site` locates the read for an allocation-failure report.
int32_t rt_fgets_str(struct rt_string* dst, int32_t fd, uint32_t limit, const rt_alloc_site* site);

// $ferror(fd, str) (LRM §21.3.7): write the message of the error the descriptor's
// most recent file operation met into the string variable at `mm` / `z` (`width`
// bits) and return its errno code, 0 and an empty message when it met none.
// Descriptor 0 reports the most recent $fopen or operation on 0; one that names
// nothing open reports -1. `flags` as rt_fgets.
int32_t rt_ferror(int32_t fd, uint8_t* mm, uint8_t* z, uint32_t width, uint32_t flags);

// $ferror(fd, str) into a `string` destination: same as rt_ferror, but always
// assigns `dst` (even the empty message when there is no error). `site`
// locates the call for an allocation-failure report.
int32_t rt_ferror_str(int32_t fd, struct rt_string* dst, const rt_alloc_site* site);

// One output destination of a $fscanf / $sscanf conversion: the must|may plane
// pointer (2*`width` bits), the z plane pointer (`width` bits), and the width. The
// conversion char in the format decides how the parsed value is stored here.
// `flags` rt_scan_narrow: `mm` is a narrow 2-state slot holding the bare iW value — only
// `width` bits are written (x/z parsed digits drop to 0 per LRM 6.3.1) and `z`
// is null.
// `flags` rt_scan_string: the destination is a `string` object. `str` / `site` are set and
// the plane fields are null / 0 — a scanned %s token is assigned to the handle
// verbatim, and any other conversion stores its value cast to string (LRM 6.16,
// sized like an unsized literal; docs/LRM_NOTES.md).
// `flags` rt_scan_real: the destination at `mm` is a `double`, or a `float` when `width` is
// 32. It gets the value nearest to the number read, whose x and z bits are 0 (LRM
// 6.12.1). A real number is rounded for a packed destination; a `string` takes
// none, and a real takes no %s.
enum {
    rt_scan_narrow = 1,
    rt_scan_string = 2,
    rt_scan_real   = 4,
};
typedef struct rt_scan_arg {
    uint8_t* mm;
    uint8_t* z;
    uint32_t width;
    uint32_t flags;
    struct rt_string*           str;
    const struct rt_alloc_site* site;
} rt_scan_arg;

// $fscanf(fd, fmt, args) (LRM §21.3.4): parse the descriptor's input per `fmt`,
// writing each conversion into the matching `args` descriptor. Supports d/o/b/h/x
// (with x/z digits), e/f/g, c, s, `*` suppression and a field width. -> the number of
// stored conversions, or -1 if the input is exhausted before the first.
int32_t rt_fscanf(int32_t fd, const char* fmt, uint32_t fmt_len, uint32_t argc, const rt_scan_arg* args);

// $sscanf(str, fmt, args): as rt_fscanf, but the source is at `buf` (`len` bytes):
// `fwd` != 0 for a dynamic string (natural order), 0 for a packed-ASCII vector.
// `unknown` != 0 says `str` holds x or z bits: nothing is scanned or written and
// the result is -1 (LRM 21.3.4.3).
int32_t rt_sscanf(const char*        buf,
                  uint32_t           len,
                  int32_t            fwd,
                  uint32_t           unknown,
                  const char*        fmt,
                  uint32_t           fmt_len,
                  uint32_t           argc,
                  const rt_scan_arg* args);

// $fread(target, fd[, start[, count]]) (LRM §21.3.4): read raw bytes from `fd` into
// a memory (or a scalar, a memory of one word), MSB-first per leaf. The destination
// geometry matches $readmem: leaf i's planes are at `mm_base` / `z_base` +
// i*`stride`, `width` bits each. `decl_left` / `decl_right` are the declared bounds of
// the memory's highest dimension, whose words `start` and `max_count` (valid per
// `flags` bit0 / bit1) address and count; `inner` points at the (left, right) pairs of
// its `inner_dims` other dimensions, outermost first (null for a memory of one), and a
// word is the row of leaves they span, filled row-major from the lowest address of
// each (LRM 21.4.3). Only the words at positions [`lo_word`, `lo_word` + `word_count`)
// of it, counted from `decl_left`, have storage, `mm_base` / `z_base` pointing at the
// first: the bytes of a word with none are read and dropped, and with `word_count` 0
// nothing is read (see rt_readmem). A nonzero `ring_cap` says the words are in a
// queue's ring (see rt_readmem). `flags` bit2 marks a narrow 2-state destination
// (bare iW leaves, null `z_base`). Returns the number of bytes read. `width` must be
// <= 64. A `start` outside the declared range reads nothing and returns 0 after a
// run-time warning located by `site` (null for the scalar form, which has no start)
// at simulation time `now`.
int32_t rt_fread(int32_t        fd,
                 uint8_t*       mm_base,
                 uint8_t*       z_base,
                 uint32_t       stride,
                 uint32_t       width,
                 uint32_t       four_state,
                 const int64_t* inner,
                 uint32_t       inner_dims,
                 int64_t        decl_left,
                 int64_t        decl_right,
                 int64_t        lo_word,
                 int64_t        word_count,
                 int64_t        ring_head,
                 int64_t        ring_cap,
                 int64_t        start,
                 int64_t        max_count,
                 uint32_t       flags,
                 const rt_loc*  site,
                 uint64_t       now);

// The warning behind rt_fread's out-of-range `start` (docs/LRM_NOTES.md 55). Goes quiet
// after a few reports from one site, like the divide-by-zero report.
void rt_fread_range_report(const rt_loc* site, int64_t start, int64_t decl_left, int64_t decl_right, uint64_t now);

// $fflush: when `has_arg` is nonzero, flush the output buffers of descriptor
// `desc` (an MCD or FD); otherwise flush every open stream (LRM 21.3.6).
void rt_fflush(int32_t desc, int32_t has_arg);

// The `flags` of rt_readmem and rt_readmem_assoc, as described at each.
enum {
    rt_mem_hex          = 1u << 0,
    rt_mem_start        = 1u << 1,
    rt_mem_finish       = 1u << 2,
    rt_mem_four_state   = 1u << 3,
    rt_mem_path_forward = 1u << 4,
    rt_mem_narrow       = 1u << 5,
    rt_mem_slice        = 1u << 6,
    rt_mem_signed_index = 1u << 7,
    rt_mem_no_array     = 1u << 8,
    rt_mem_write        = 1u << 9,
    rt_mem_fixed        = 1u << 10,
    rt_mem_bad_address  = 1u << 11,
};

// $readmemh / $readmemb (LRM 1800-2023 §21.4): load a hex/binary text file into an
// unpacked-array memory. `path_buf`/`path_len` carry the filename as a packed-ASCII
// vector, or as bytes in natural order when flags bit4 is set (a string-object
// filename); `mm_base`/`z_base` point at leaf 0's must|may and z words in the state
// buffer, strided by `stride` (`z_base` is null when the memory's slot stores no z
// word); `width` is a leaf's width. `decl_left`/`decl_right` are the declared bounds
// of the memory's highest dimension, the addresses `@addr` and start/finish name; a
// word of it is the row of leaves the other `inner_dims` dimensions span, whose
// (left, right) pairs `inner` lists outermost first (null for a memory of one). The
// file's numbers fill a row row-major, each dimension from its lowest address to its
// highest (LRM 21.4.3). Only the words at positions [`lo_word`, `lo_word` +
// `word_count`) of that dimension, counted from `decl_left`, have storage, and
// `mm_base` / `z_base` point at the first of them: all of the memory, or the part of a
// slice that lies in its array (a slice may hang off it, or its index be invalid,
// LRM 7.4.5). A word with none has the file's numbers dropped, with a warning, and a
// load with `word_count` 0 names no word and does nothing. A nonzero `ring_cap` says
// the words are in a queue's ring: `mm_base` / `z_base` then point at its slot 0 and
// the first word that exists is at slot `ring_head`, the next after it, wrapping at
// `ring_cap` slots. `flags` bit0=hex, bit1=has_start, bit2=has_finish,
// bit3=four_state, bit4=path_forward, bit5=narrow (a 2-state memory of bare iW leaves),
// bit6=slice (`start` and `finish` have to lie in the declared range, or nothing is loaded),
// bit9=write, and for a write bit10=fixed-size array or indexed slice, bit11=`start` or
// `finish` has an x or z bit or is too large for an address.
// A write is $writememh / $writememb (LRM 21.5): the same words are written to the file, one
// leaf per line in the digits of $display, `start` to `finish` in that order, `start` upward
// when only it is given, else all from the lowest address. No `@` lines. The file is created
// or emptied even for an array of no words. With bit10 an address with no storage is written
// as x (0 in a 2-state array). A `start` or `finish` outside the range, unknown or too large is an error,
// and the file is left alone. Returns 0.
// An `@` address of the file outside the range the task names ends the load with an error,
// the words before it staying loaded (LRM 21.4); `site` locates that and the load's other
// diagnostics at the call (null for none). Returns the number of leaves the load changed,
// and sets `*stored`, unless that is null, if the load stored any.
uint32_t rt_readmem(const char*    path_buf,
                    uint32_t       path_len,
                    uint8_t*       mm_base,
                    uint8_t*       z_base,
                    uint32_t       stride,
                    uint32_t       width,
                    const int64_t* inner,
                    uint32_t       inner_dims,
                    int64_t        decl_left,
                    int64_t        decl_right,
                    int64_t        lo_word,
                    int64_t        word_count,
                    int64_t        ring_head,
                    int64_t        ring_cap,
                    int64_t        start,
                    int64_t        finish,
                    uint32_t       flags,
                    const rt_loc*  site,
                    uint8_t*       stored);

// -- Value-change dump (VCD, LRM 1800-2023 §21.7; design in docs/design/waveforms.md) --
//
// Registration is table-based: at the $dumpvars site the design hands
// rt_vcd_dumpvars one constant table of its scope tree. A row's plane pointers are
// live pointers into the design state (stable for the run), so the runtime needs no
// offset math or state base.

// rt_vcd_row flags of a variable: bit 0 four-state (has x/z; clear for a 2-state
// `{ iW }` slot, whose single iW word is read as the value, with must == may and no z
// plane), bit 1 real (the value word is an IEEE-754 bit pattern, dumped as
// `r<decimal>`; width 64 double / 32 shortreal), bit 2 event (dumped as the bare
// pulse `1<id>` at each trigger; `mm` is the address of the event variable rather
// than a value slot, and `z` is null), bit 3 hidden (registered for the identifier
// code an alias row names, with no `$var` line of its own: storage only an alias
// declares), bit 4 escaped (an ARRAY's leaf is an escaped identifier, LRM 5.6.1, so each
// element is written `\<leaf> [<addr>]`).
#define RT_VCD_FLAG_FOUR_STATE 1u
#define RT_VCD_FLAG_REAL       2u
#define RT_VCD_FLAG_EVENT      4u
#define RT_VCD_FLAG_HIDDEN     8u
#define RT_VCD_FLAG_ESCAPED    16u

// The scope_type of a `$scope` (LRM 21.7.2.1).
#define RT_VCD_SCOPE_MODULE   0u
#define RT_VCD_SCOPE_BEGIN    1u
#define RT_VCD_SCOPE_FORK     2u
#define RT_VCD_SCOPE_FUNCTION 3u
#define RT_VCD_SCOPE_TASK     4u

// What a row of the table is, and the members it uses:
//   SCOPE    `$scope`: `name`, and `flags` an RT_VCD_SCOPE_* value
//   UPSCOPE  `$upscope`
//   VAR      one dumped variable: `name` its leaf reference, `width` its bit width
//            (any width; wider than 64 bits travels as multiple words), `flags`,
//            `mm` its packed must|may plane pointer, `z` its z plane pointer (null
//            for a never-z or 2-state slot), `index`
//   ARRAY    a whole unpacked array (memory), one $var per element, named
//            `<name>[<addr>]` (`\<name> [<addr>]` with RT_VCD_FLAG_ESCAPED) over the
//            declared address range [left:right]. Element
//            k's planes sit at `mm + k*stride` (and `z + k*stride`, or z null).
//            `width` / `flags` describe one element, `index` is the first's. One row
//            keeps the emitted design independent of the array size.
//   ALIAS    one more reference name for the variable of dump-var index `index`
//            (registered before or after this row): a $var line on that variable's
//            identifier code, which LRM 21.7.2.3 allows. `width` / `flags` as VAR.
//            A one-bit variable is a scalar to a name with no range and a vector
//            to one with a range, which write its values differently (21.7.2.2),
//            so those that differ from the variable get a second code.
// VAR, ARRAY and ALIAS rows also give what the $var line says of the declaration:
// `var_type`, and `range`, the index range `[msb:lsb]` of a vector or else empty.
#define RT_VCD_ROW_SCOPE   0u
#define RT_VCD_ROW_UPSCOPE 1u
#define RT_VCD_ROW_VAR     2u
#define RT_VCD_ROW_ARRAY   3u
#define RT_VCD_ROW_ALIAS   4u

typedef struct rt_vcd_row {
    uint32_t       kind; // RT_VCD_ROW_*
    uint32_t       name_len;
    const char*    name;
    uint32_t       width;
    uint32_t       flags;
    const uint8_t* mm;
    const uint8_t* z;
    uint32_t       count; // elements of an ARRAY
    uint32_t       stride;
    int64_t        left;
    int64_t        right;
    // The number rt_vcd_touch knows the variable by. The design assigns it, and
    // registration asserts that it numbers the variables the same way.
    uint32_t    index;
    const char* var_type;
    const char* range;
} rt_vcd_row;

// $dumpfile: record the output path and the unevaluated call text for $version
// (LRM 21.7.2.3). When `forward` is 0 the path is a right-justified packed-ASCII
// vector (byte 0 = last character), as the backend spills a packed value; when 1
// it is the natural-order bytes of a string object. The file is opened at
// rt_vcd_dumpvars.
void rt_vcd_open(const char* path_buf, uint32_t path_len, uint32_t forward, const char* call_buf, uint32_t call_len);

// $dumpvars (LRM 21.7.1.2): the first call opens the file, writes the header from the
// `n` rows and arms the initial full dump; a later one does nothing. `wheel` is
// cached for the close-time flush; `tick_fs` sets the timescale.
void rt_vcd_dumpvars(void* wheel, uint64_t tick_fs, const rt_vcd_row* rows, uint32_t n);

// Mark variable `idx` changed this instant (activity-driven dirty set). Called
// from the design at each write to a dumped scalar signal (blocking store and NBA
// commit); the next rt_vcd_flush visits only the marked variables. A no-op when
// dumping is not active.
// Non-zero while VCD dumping is active. The JIT loads this to skip the
// rt_vcd_touch call when nothing is being dumped (see BodyEmitter::emit_guarded_vcd_touch).
extern unsigned char rt_vcd_active;
void rt_vcd_touch(uint32_t idx);

// Mark the `count` variables [base, base+count) changed -- used for a whole
// unpacked-array (memory) write, where `base` is the array's first element var.
// A blocking element write touches the single element; an NBA array commit
// touches the whole array (the runtime queue does not carry per-element indices).
void rt_vcd_touch_range(uint32_t base, uint32_t count);

// Postponed-region sample at a settled instant, called from the sim loop before
// the wheel advances (`tick` is rt_wheel_now). Under one `#tick` marker it emits
// the step's sections ($dumpvars / $dumpoff / $dumpon / $dumpall), or else the
// changed variables; a step with neither emits nothing.
void rt_vcd_flush(uint64_t tick);

// $dumpoff / $dumpon / $dumpall / $dumpflush (LRM §21.7.1.3-6). $dumpoff and
// $dumpon switch dumping at the call, so the last one run in a time step decides.
// They and $dumpall each add a section (21.7.2.3) that the step's rt_vcd_flush
// writes with the values the step settled on, so rt_vcd_flush stays the sole
// producer of records. dumpflush drains the output buffer to disk immediately.
void rt_vcd_off(void);
void rt_vcd_on(void);
void rt_vcd_all(void);
void rt_vcd_dumpflush(void);

// $dumplimit (LRM §21.7.1.5): stop dumping once the file reaches `bytes` bytes.
// 0 means unlimited. May be called before or after $dumpvars. The writer admits
// each unit of text (a header line, a time marker, a section, a value change)
// against the count, so the file never exceeds it: the dump stops before the first
// unit that would not fit with the cutoff comment, which records the cutoff, and
// dumping stays off for the rest of the run ($dumpon / $dumpall do not resume).
void rt_vcd_limit(uint64_t bytes);

// Final flush of the in-progress instant + output buffer, then close the file.
// Called by rt_sim_run after the final blocks, however the run ended. The fatal exits call it too.
void rt_vcd_close(void);

// Called by a fatal signal's handler before the process ends: the file gets every
// record up to the last completed time step, a section at least. Async-signal-safe.
// Returns once that is written, or immediately when nothing can write it (no dump,
// the caller is a forked child, the writer itself crashed, a flush is under way), or after the writer makes no
// progress for a second. A no-op on Windows.
void rt_vcd_crash_flush(void);

// Run `handler` for every signal that ends a process on an internal fault
// (SIGABRT, SIGSEGV and their like), once: the disposition is the default again
// while it runs, so raising the signal again, or a second one, ends the process.
// It runs on a stack of its own in the calling thread, so a stack overflow
// reaches it.
void rt_catch_fatal_signals(void (*handler)(int));

// -- $random --
//
// $random (LRM 1800-2023 §20.15.1): return the next value of the simulator's
// global random stream as a signed 32-bit integer. Clotho implements the
// IEEE Std 1800-2023 Annex N generator (rtl_dist_uniform over the full int32 span)
// from an unseeded global stream starting at seed 0, so the stream is
// deterministic and identical from run to run. The generator is process-global,
// matching the single-simulator-per-process model.
int32_t rt_random(void);

// -- Probabilistic distribution functions (LRM §20.15.2) and $random(seed) --
//
// Implementations of the distribution algorithms IEEE Std 1800-2023 (formerly
// IEEE 1364) defines in Annex N. The LRM mandates the exact algorithm so every
// conforming tool produces the same stream from the same seed (and these match
// iverilog's output byte-for-byte). Each takes the caller's inout `seed` (the
// whole PRNG state, one int32) plus the distribution parameters, and returns the
// updated seed packed in the high 32 bits with the signed integer draw in the
// low 32 — the JIT slices the two halves, writing the seed back to the lvalue.
//
// $random(seed) is exactly rt_dist_uniform(seed, INT32_MIN, INT32_MAX) and is
// lowered through this same path (the unseeded $random above keeps its own
// process-global stream).
uint64_t rt_dist_uniform(int32_t seed, int32_t start, int32_t end);
uint64_t rt_dist_normal(int32_t seed, int32_t mean, int32_t deviation);
uint64_t rt_dist_exponential(int32_t seed, int32_t mean);
uint64_t rt_dist_poisson(int32_t seed, int32_t mean);
uint64_t rt_dist_chi_square(int32_t seed, int32_t df);
uint64_t rt_dist_t(int32_t seed, int32_t df);
uint64_t rt_dist_erlang(int32_t seed, int32_t k, int32_t mean);

// -- $urandom / $urandom_range (LRM §18.13) --
//
// Unlike $random/$dist_* the LRM leaves the $urandom algorithm unspecified,
// requiring only that it be deterministic and per-process ("thread") stable. Its
// RNG is a per-thread xoshiro256++ generator whose 256-bit state lives in the
// coroutine frame of the process (or spawned child) that owns the thread; a
// function or task draws from its caller's, reached through the call ABI. The
// draw and the $urandom_range mapping are inlined into the JIT (no runtime call
// per draw). The only runtime entry is seeding a state from a 64-bit selector
// (splitmix64 expansion): the process index at startup, one draw of the parent's
// stream for a spawned child, or the user seed for $urandom(seed).
// A modern integer PRNG (not the $random LCG) is chosen for quality and speed
// per PRINCIPLES.md's "unspecified -> pick performance and simplicity"; the stream is
// therefore intentionally not iverilog-identical (docs/lrm/25.md).
void rt_urandom_seed(uint64_t* state, uint64_t seed);

// -- randc cyclic randomization (LRM §18.6) --
//
// One cyclic draw for a `randc` property. `seen` is that property's 256-bit
// "already used this cycle" bitmap (4 words, word 0 holding values 0-63) and
// `nvals` is its value count, in [1, 256]: 1 << width for an integral property,
// the number of named constants for an enum. Picks uniformly among the values
// in [0, nvals) whose bit is still clear, sets that bit and returns the value;
// when no bit is clear the permutation has been exhausted, so the bitmap is
// cleared first and a fresh cycle begins -- LRM §18.6's guarantee that no value
// repeats until every one has been drawn.
//
// Draws exactly once, from `rng`: the object's own xoshiro256++ state (LRM
// §18.14.2), not the randomizing process's stream, which is what keeps an
// object's randc sequence stable regardless of which thread randomizes it.
// Unlike the inlined $urandom draw this is a real call -- selecting the i-th
// clear bit is a popcount-and-scan over four words, too much to inline at every
// randc site.
uint32_t rt_randc_next(uint64_t* seen, uint32_t nvals, uint64_t* rng);

// -- Constraint solving (LRM 18, Constraints.cpp) --

// A constraint of a model, as an invalid one is reported.
struct rt_crv_constraint {
    const char*   block;
    const rt_loc* at;
};

// What a variable has to do with the array of a key, as ir::CrvDepKind.
enum rt_crv_dep_kind {
    RT_CRV_READ, // it is an element of the array, or its value or identity reads the number of them
    RT_CRV_USE,  // it is the size of the array, as size() reads it
    RT_CRV_MAY,  // it is a foreach whose body uses that size
    RT_CRV_LOOP, // it is the marker of a foreach: undecided to the walk, with no key
};

// rt_crv_dep's `variable` for what every block of a part depends on.
#define RT_CRV_PART (~(uint32_t)0)

// rt_crv_part's `iteration` for a part that is not one of a foreach, as ir::kCrvRootPart.
#define RT_CRV_ROOT (~(uint64_t)0)

// A model, emitted by the backend as a constant global whose address identifies it: that
// of the constraints of one class, or of the body of one `foreach` of them.
struct rt_crv_model {
    const uint8_t*                   bytes; // crv::Builder::finish
    uint64_t                         length;
    const char*                      class_name;  // empty for a std::randomize() call
    const struct rt_crv_constraint*  constraints; // one per constraint of the model
    uint32_t                         constraint_count;
    uint32_t                         variable_count;
    uint32_t                         block_count; // constraint blocks: one enable flag each
    const char* const*               names; // by key, in the model of a class whose solves choose sizes
    uint32_t                         name_count;
    uint32_t                         chooses_sizes;
    // What the priorities of the soft constraints of a part of this model begin with: for a
    // root part all of it, for an iteration of a `foreach` after those of the part around it
    // and before the iteration (crv_part).
    uint32_t rank;
    uint32_t soft; // 1 more than the index of the first soft constraint or `disable soft`, or 0
};

// One solve: rt_crv_begin; then the parts, each the values of its variables followed by
// rt_crv_part; then rt_crv_solve and rt_crv_result. The parts are the root ones first, that of
// an inline constraint block (LRM 18.7), if the call has one, and that of the class, and then one
// for each iteration of a `foreach`. A variable of a part has a value (rt_crv_put), stands
// for a random variable (rt_crv_ref) or, with neither, is an evaluation error.
//
// rt_crv_ref: `object`, `key` and `element` identify the random variable, a scalar being
// element 0; the variables that name one share it. The first one says whether it is chosen
// (`active`) or has `value`.
//
// rt_crv_block: the enable flags of the blocks of the part described next, 64 to a word, with
// bit k of word `word` for block word*64+k, the flag set when the block is in force. A block
// without a flag is in force. Each part is given its flags by the calls before its rt_crv_part.
//
// rt_crv_part: returns the number of the part. `iteration` counts the parts of the current run
// of its `foreach`, or is RT_CRV_ROOT; `parent` is the number of the part whose `foreach` that
// is, unused for a root part.
//
// rt_crv_member: the part described next is a member of list `list` of the model of part
// `part`, as one element of an array that a constraint of that part reads as a whole.
//
// rt_crv_share: called before the rt_crv_part of the part with `list`. 1 if the list takes the
// members of the list of an earlier part that was shared with the same `place`, `node` and
// values in this solve; else 0, and its members are to be described. `place` and `node` say
// what the members translate and what the list does with them. The values are those that
// rt_crv_share_value has given since the last rt_crv_share.
//
// rt_crv_held: whether part `part` and those after it, which have no random variables, are
// satisfied; it drops them. It reports nothing.
//
// rt_crv_size: with `loop`, the length of a foreach over the array, which is 0 where the solve
// has yet to choose the size: what the loop reads waits for it.
//
// In a class whose constraints use the size of a rand dynamic array or queue, rt_crv_ref also
// names such a size, `size` being 1 and `value` the elements the array holds, rt_crv_dep says
// which arrays a variable of the part being described depends on, and rt_crv_size gives the
// number of elements the array has in this solve. rt_crv_begin's `first` is 1 in the first solve
// of an object in a call.
//
// `session` is that of the randomize() call; the values are kept for each of its objects. rt_crv_solve returns 1 if
// solved; 2 if it has only chosen sizes, and the parts are to be described again; 0 leaves no values and reports an
// invalid constraint. rt_crv_result: 1 if the solve had the random variable, or the size, whose value rt_crv_value then
// returns, else 0. The value is returned and not stored through a pointer: an address of a frame variable that is given
// to a call keeps LLVM from splitting up the whole frame.
void     rt_crv_begin(uint32_t first);
void     rt_crv_put(uint32_t variable, uint64_t value);
void     rt_crv_block(uint32_t word, uint64_t bits);
void     rt_crv_ref(uint32_t variable,
                    uint64_t object,
                    uint32_t key,
                    uint64_t element,
                    uint32_t size,
                    uint32_t active,
                    uint64_t value);
uint64_t rt_crv_part(const struct rt_crv_model* model, uint64_t iteration, uint64_t parent);
void     rt_crv_dep(uint32_t variable, uint32_t key, uint32_t kind);
void     rt_crv_member(uint64_t part, uint32_t list);
uint64_t rt_crv_share(uint64_t place, uint64_t node, uint32_t list);
void     rt_crv_share_value(uint64_t value);
uint64_t rt_crv_held(uint64_t part);
uint64_t rt_crv_solve(uint64_t session, uint64_t* rng);
uint64_t rt_crv_result(uint64_t session, uint64_t object, uint32_t key, uint64_t element, uint32_t size);
uint64_t rt_crv_value(uint64_t found);
uint64_t rt_crv_size(uint32_t key, uint64_t current, uint32_t loop);
// Drops the results of the object in turn, which has no solve in this call.
void rt_crv_forget(uint64_t session);
// `variable` of the part being described, where no value has been given for it, is one of an
// array element or object that does not exist.
void rt_crv_missing(uint32_t variable);
// The $randomize that a call with inline constraints reached on an object of class `cls`, the
// static class of the call, was not compiled for such a call. An internal error: stops the run.
[[noreturn]] void rt_rand_not_compiled(const char* cls);

// -- randomize() sessions (LRM 18.5.8, Randomize.cpp) --
//
// One per call of randomize() that needs one (SessionNeed, lower/Random.cpp), and per
// std::randomize of class handles; the token is its depth among the calls in progress. `key` identifies a random
// variable of an object: twice its ordinal, plus 1 for a static one. The code that begins a session ends it, saying
// whether the call returned 1: only then are the warnings of its solves printed.
// A call with inline constraints (LRM 18.7) begins its session at the call site, with
// rt_rand_begin_scope and rt_rand_root, and then gives it the called object's generator
// with rt_rand_use_rng.

// What is constant about one call of randomize() in the design. `names` is what its
// arguments name (LRM 18.11), or null when it has none: the number of words for object
// variables, the number for static ones, then those words, with bit `ordinal % 64` of word
// `ordinal / 64` set for a variable they name. In a design without constraints `at` is null,
// and a call without arguments has no record: rt_rand_begin takes null.
struct rt_rand_call {
    const struct rt_loc* at;
    const uint64_t*      names;
};
void     rt_rand_use_rng(uint64_t session, uint64_t* rng);
uint64_t rt_rand_begin(const struct rt_rand_call* call, uint64_t object, uint64_t* rng);
uint64_t rt_rand_begin_scope(const struct rt_rand_call* call, uint64_t seed);
void     rt_rand_root(uint64_t session, uint64_t object);
uint64_t rt_rand_next(uint64_t session);
uint64_t rt_rand_ask(uint64_t session);
uint64_t rt_rand_key(uint64_t session);
uint64_t rt_rand_index(uint64_t session);
void     rt_rand_answer(uint64_t session, uint64_t object);
uint64_t rt_rand_hook(uint64_t session);
uint64_t rt_rand_rewalk(uint64_t session);
uint64_t rt_rand_at(uint64_t session, uint64_t index);
void     rt_rand_link(uint64_t session, uint64_t object, uint32_t key, uint64_t index);
uint64_t rt_rand_named(uint64_t session, uint64_t object);
uint64_t rt_rand_names(uint64_t session, uint32_t shared, uint32_t index);
void     rt_rand_leave_out(uint64_t session, const void* variable);
uint64_t rt_rand_left_out(uint64_t session, const void* variable);
uint64_t rt_rand_take(uint64_t session, const void* variable);
void     rt_rand_swap(uint64_t session, uint64_t* rng);
void     rt_rand_end(uint64_t session, uint64_t succeeded);

// -- Plusargs (LRM §21.6) --
//
// Command-line arguments prefixed with `+` (everything after the leading `+`
// dropped), in the order given on the command line, as rt_run received them.
// Not thread-safe (matches the single-simulator-per-process model elsewhere in
// the runtime, e.g. $random / the file table).

// $test$plusargs(str) (LRM §21.6): search the plusargs in order; -> nonzero
// iff some plusarg's prefix matches every character of `s` (`len` bytes).
int32_t rt_test_plusargs(const char* s, uint32_t len);

// $value$plusargs(user_string, var) (LRM §21.6): `prefix`/`prefix_len` are
// the plusarg_string portion of user_string (a compile-time literal); `conv`
// is the lowercase format character. Searches the plusargs in order for one
// whose prefix matches `prefix`. If there is none, `arg` is left untouched and
// the result is 0. Otherwise the rest of it is converted into `arg` as a $sscanf
// conversion is, and the result is 1. Three things differ: %s takes all of the
// rest, an empty rest is zero or empty, and one that is not a single number gives
// 'bx.
int32_t rt_value_plusargs(const char* prefix, uint32_t prefix_len, uint32_t conv, const rt_scan_arg* arg);

// -- The log of nonblocking updates --
//
// Nonblocking updates are performed in the order they were created, whatever they write
// (LRM 4.6 b), 10.4.2), so they wait in one log. A record starts with rt_nba_rec; what follows
// is laid out and filled by the backend and read only by the commit function of its kind. A
// record never moves, and its size is a multiple of 8.

typedef struct rt_nba_rec {
    const struct rt_nba_kind* kind;
    void*                     owner; // the instance record the commit function works in, or null
} rt_nba_rec;

enum {
    RT_NBA_NO_ROOTS  = 0,
    RT_NBA_WORDS     = 1, // a class handle may be in any aligned word
    RT_NBA_CONTAINER = 2, // the owned value is a container, of `container_kind`
    RT_NBA_EVENT     = 3, // the owner is an event object
};

typedef struct rt_nba_kind {
    // Performs the updates from `rec` on that have this commit function and the owner of `rec` and
    // lie before `end`, and returns the first record it did not perform, or `end`.
    void* (*commit)(void* rec, void* end);
    uint32_t                  size; // of a record
    uint32_t                  leaf; // which of the kinds with this commit function it is
    uint32_t                  roots;
    uint32_t                  offset;
    uint32_t                  container_kind;
    // Non-null if a record owns a string or a container: the value at `offset`, one element of
    // this descriptor. Performing the update moves it out, and the runtime destroys that of an
    // update it never performs.
    const struct rt_elem_ops* ops;
} rt_nba_kind;

// Records are appended at `at`; the chunk ends at `end`. Updates wait exactly if `at` is not `start`.
typedef struct rt_nba_log_state {
    uint8_t* at;
    uint8_t* end;
    uint8_t* start;
} rt_nba_log_state;
extern rt_nba_log_state rt_nba_log;

// Room for a record of `size` bytes when the chunk has none left.
void* rt_nba_grow(uint32_t size);

// Performs the updates that waited when `at` was `to`. Those created meanwhile stay.
void rt_nba_commit(void* to);

// Calls `wake(owner)` once when the pass has performed its updates, however often it is asked to.
void rt_nba_wake_later(void (*wake)(void* owner), void* owner);

// Forgets all updates, also those that wait.
void rt_nba_reset(void);

// Triggers the event object `event` with the updates, as `->> e` does (LRM 15.5.1). None is null.
void rt_nba_event(uint64_t event);

// -- Container element lifecycle descriptors --
//
// A dynamic array / queue element is described by a constant rt_elem_ops the
// backend materializes per element type. A POD element (plane scalar / real /
// packed vector / class handle) is pure bytes: init is a proto memcpy, copy a
// memcpy, deinit a no-op. A managed element owns heap somewhere (a string, a
// nested container, or - future - an aggregate with such leaves) and recurses
// through the descriptor. Every element type is trivially RELOCATABLE (no
// self-pointers), so the containers move elements by raw memcpy (ring growth,
// insert / delete shifts, pop-out) even when managed; only DUPLICATION and
// destruction dispatch through the descriptor.
typedef struct rt_elem_ops rt_elem_ops;

// One heap-owning leaf of an aggregate element: byte offset of its slot inside
// the element image, and its own descriptor.
typedef struct rt_elem_leaf {
    uint64_t           offset;
    const rt_elem_ops* ops;
} rt_elem_leaf;

// Element kinds, by lifecycle shape.
enum {
    rt_elem_pod       = 0, // raw bytes; proto init, memcpy copy, no deinit
    rt_elem_string    = 1, // one rt_string handle
    rt_elem_dynarr    = 2, // one rt_dynarr handle; `inner` describes ITS element
    rt_elem_queue     = 3, // one rt_queue handle; `inner` describes ITS element
    rt_elem_aggregate = 4, // fixed byte image with `nleaves` heap leaves
    rt_elem_assoc     = 5, // one rt_assoc handle; `inner` describes ITS value element
    rt_elem_event     = 6, // one event handle; init binds a NEW object (Table 6-7)
};

// The four trailing fields are the GC's (docs/design/garbage-collection.md).
//
// `nhandles` / `handles` describe the class-handle words inside ONE element image,
// by byte offset: a bare class-handle element is `nhandles == 1` at offset 0, an
// aggregate element lists the handles reachable without leaving its image, and a
// nested container element lists none (its handles are found by recursing through
// `inner`).
//
// `nkeyshape` / `keyshape` describe an associative array's normalized KEY bytes,
// and exist because a key is a strong reference the collector has to decode:
// `m[obj] = 1` keeps `obj` alive and `m.first(k)` hands the handle back, so the
// key bytes are the only copy of it. They are present exactly when the key type
// can reach a class or event handle. The shape is a program (rt_key_* below), not
// a table of offsets, because a key that holds a string or a container has no
// fixed layout (containers.md): the collector walks the bytes the way the
// serializer wrote them. A bare handle key is the one-word program { handle }.
// A handle is 8 big-endian bytes and unsigned, so there is no sign flip to undo.
struct rt_elem_ops {
    uint32_t            kind;
    uint32_t            nleaves; // rt_elem_aggregate only
    uint64_t            stride;  // element slot bytes
    const void*         proto;   // power-on byte image, `stride` bytes
    const rt_elem_ops*  inner;   // rt_elem_dynarr / rt_elem_queue / rt_elem_assoc only
    const rt_elem_leaf* leaves;  // rt_elem_aggregate only
    uint32_t            nhandles;
    uint32_t            nkeyshape;   // rt_elem_assoc only; words in `keyshape`
    const uint32_t*     handles;
    const uint32_t*     keyshape;    // rt_elem_assoc only
    // rt_elem_copy and rt_elem_destroy (Element.h) with this descriptor folded in, or null.
    // The backend makes them for a struct of few leaves that a design may copy or destroy more
    // than once, because the runtime reads the table of leaves again for every element.
    void (*copy)(void* dst, const void* src, const rt_alloc_site* site);
    void (*destroy)(void* slot);
    // rt_elem_queue only: the `[$:N]` max index N of the queue the element IS (0 is
    // unbounded), so copying one over another truncates to what the destination
    // holds (LRM 7.10.5). Appended, like the GC fields.
    uint64_t bound;
};

// The words of a key shape: a sequence of nodes in serialization order, each an
// opcode followed by its operands. A body is a nested sequence of `w` words.
//
//   skip n              n bytes that hold no handle
//   handle              8 big-endian bytes: the identity number of a class or
//                       event object (Gc.h, rt_gc_identity), 0 for null
//   string              a u32 big-endian length, then that many bytes
//   seq w body          a u32 big-endian count, then the body once per element
//                       (a queue or dynamic array)
//   rep n w body        the body n times (a fixed unpacked array)
//   map kw vw key value a u32 big-endian count, then per entry a u32 big-endian
//                       key length, the nested array's own key bytes, and the
//                       value. `kw == 0` says the key bytes hold no handle and
//                       are passed over by their length; `value` is `vw` words.
//
// Everything but the outermost decision is complete: a body describes bytes
// that hold no handle too, because the walk has to get past them.
enum {
    rt_key_skip   = 0,
    rt_key_handle = 1,
    rt_key_string = 2,
    rt_key_seq    = 3,
    rt_key_rep    = 4,
    rt_key_map    = 5,
};

// Visit every live element image of an associative array, in unspecified order,
// passing the normalized key bytes alongside; `elem` is null for an entry whose
// element is being built (rt_assoc_put_ptr). Exported for exactly one caller --
// the collector's precise walk -- because the map itself (an unordered_dense of
// per-entry SlotVec blocks, AssocMap) is internal to runtime/AssocArray.cpp and
// its payloads relocate on rehash, so no external code can iterate it by address.
void rt_assoc_visit(const struct rt_assoc* h,
                    void (*visit)(void* elem, const uint8_t* key, uint32_t klen, void* ctx),
                    void* ctx);

// -- The relocation epoch --
//
// Every container handle carries a monotone `epoch`, bumped by each operation
// that can change the mapping from a logical index to a byte address: a
// reallocation, a reindexing insert / delete, a length change, or a whole-value
// replacement. Writing an existing element does NOT bump it, and neither does
// reversing, shuffling or sorting the elements, except for the epoch of a
// container inside one of them, which has moved.
//
// Its purpose is `ref` safety (docs/design/data-model.md). A `ref` whose
// actual is a container element carries a witness chain: `&handle->epoch` plus
// the epoch observed when the ref was formed, one pair per container level;
// every dereference in the callee re-reads the field and compares. A mismatch
// means the container was restructured while the ref was live, so the interior
// pointer is dangling — reported as a located fatal instead of corrupting memory.
//
// The epoch belongs to the handle rather than a side table so that it survives
// assign / move correctly: the destination's epoch ADVANCES, and is never
// copied from the source. It is deliberately not reset by a delete, so an epoch
// is never reused within a run.
//
// A stable (non-relocatable) place — a module signal, a frame local, a fixed
// unpacked array element, a class property — has no epoch to check, so a ref
// formed through one passes no chain at all (a null pointer) and the callee's
// guard is one compare against it.

// -- SystemVerilog dynamic arrays --
//
// The dynamic array type (LRM §7.5): a runtime-sized vector of a fixed-width
// element. The value lives in a 24-byte caller-owned handle embedded in design
// state (same ownership model as rt_string): `data` points at one heap buffer of
// `len` elements, each `stride` bytes (the backend's per-element slot size),
// malloc-owned by the handle. Copies are eager deep copies; handles never share
// storage. A handle powers on zeroed — { null, 0, 0 } is the empty array — and is
// released with rt_dynarr_delete. The per-element record layout is defined by the
// backend; the runtime owns only the raw byte buffer.
typedef struct rt_dynarr {
    void*    data;
    uint64_t len;
    // Relocation epoch: bumped by new / new_copy / delete / assign / move.
    uint64_t epoch;
} rt_dynarr;

// arr = new[n]: (re)allocate `h` to `n` elements, constructing each from the
// descriptor's proto. Destroys the prior elements and frees the buffer. `n` is
// signed because LRM §7.5.1 gives the size expression a signed type; a negative
// `n` is a fatal rather than the huge unsigned request its bits would name.
// `site` is where the `new[]` sits in the source, for the failure report.
void rt_dynarr_new(rt_dynarr* h, const rt_elem_ops* ops, int64_t n, const rt_alloc_site* site);

// arr = new[n](src): like rt_dynarr_new, but the low min(n, src->len) elements
// are first deep-copied from `src`; any remaining take the proto (LRM §7.5.1).
// `src` may alias `h` (a self-resize). `n` is signed and a negative one is a
// fatal, and `site` locates the allocation, both as for rt_dynarr_new.
void rt_dynarr_new_copy(rt_dynarr* h, const rt_elem_ops* ops, int64_t n, const rt_dynarr* src,
                        const rt_alloc_site* site);

// arr.delete(): destroy every element, free the buffer, reset to the empty
// array. Idempotent.
void rt_dynarr_delete(rt_dynarr* h, const rt_elem_ops* ops);

// dst = src: deep copy `src`'s elements into `dst` (value semantics, LRM
// §7.5). A no-op when dst == src. `site` is the assignment's source location,
// for the report if the copy cannot be allocated.
void rt_dynarr_assign(rt_dynarr* dst, const rt_dynarr* src, const rt_elem_ops* ops,
                      const rt_alloc_site* site);

// Move `src`'s buffer into `dst` (ownership transfer): destroy `dst`'s elements
// and buffer, take `src`'s, leave `src` empty. Both epochs advance. The
// nonblocking-assignment commit path, where the RHS was already deep-copied
// into `src` in the Active region. A no-op when dst == src.
void rt_dynarr_move(rt_dynarr* dst, rt_dynarr* src, const rt_elem_ops* ops);

// -- Array ordering methods (LRM 7.12.2) --
//
// They reorder the elements in place, moving whole slots.

// How a container stores a number or a string: an element of it, or a key to sort by.
enum {
    rt_scalar_integral = 0,
    rt_scalar_real     = 1, // a double, or a float where `width` is 32
    rt_scalar_string   = 2, // an rt_string
};

typedef struct rt_scalar {
    uint64_t stride; // from one to the next
    uint32_t kind;
    uint32_t width;
    // rt_scalar_integral only. The slot starts with an integer that holds the `width` bits
    // of the value and, for a 4-state one, `width` more above them that differ from the value
    // exactly in its x and z bits. `z_off` is the offset of the slot's z word, 0 for none.
    uint32_t is_signed;
    uint32_t four_state;
    uint32_t z_off;
} rt_scalar;

// arr.reverse(): reverse the element order in place.
void rt_dynarr_reverse(rt_dynarr* h, const rt_elem_ops* ops);

// arr.sort() and, `descending`, arr.rsort(). `keys` holds the value of the `with` clause for
// each element and `key` describes it; without a clause `keys` is null, the elements are the
// keys, and `key` describes them. Equal keys leave their elements in the order they are in.
// `site` locates the call, for the report if memory runs out.
void rt_dynarr_sort(rt_dynarr*           h,
                    const rt_elem_ops*   ops,
                    const rt_dynarr*     keys,
                    const rt_scalar*     key,
                    uint32_t             descending,
                    const rt_alloc_site* site);

// arr.shuffle() (LRM 7.12.2): randomize element order in place via `rng`, the
// process's 256-bit xoshiro256++ frame state (LRM 18.13); advances that state.
void rt_dynarr_shuffle(rt_dynarr* h, const rt_elem_ops* ops, uint64_t* rng);

// -- SystemVerilog queues --
//
// The queue type (LRM §7.10): a runtime-sized double-ended vector of a
// fixed-width element. The value lives in a 40-byte caller-owned handle embedded
// in design state (same ownership model as rt_string / rt_dynarr): `base` points
// at one heap ring buffer of `cap` elements, each `stride` bytes; the `len` live
// elements occupy physical slots (head + i) mod cap for i in [0, len). Copies are
// eager deep copies; handles never share storage. A handle powers on zeroed —
// { null, 0, 0, 0, 0 } is the empty queue — and is released with
// rt_queue_delete_all. The per-element record layout is defined by the backend;
// the runtime owns only the raw byte buffer.
typedef struct rt_queue {
    void*    base;
    uint64_t head;
    uint64_t len;
    uint64_t cap;
    // Relocation epoch: bumped by every push / pop / insert / delete / assign /
    // move / append_range. A ring grow relocates
    // the buffer and an insert or delete reindexes it, and even a push that fits
    // changes `len` — hence the meaning of `q[$]` — so every one of these bumps.
    uint64_t epoch;
} rt_queue;

// Add a copy of `elem` before position `at` to a ring that is full: allocate a larger
// buffer (geometric growth, so repeated pushes stay amortised O(1)), put the copy and
// the live elements into it from head == 0 and free the old one. `h->len` is left for
// the caller to advance. `site` locates the push for the report if the buffer cannot be
// allocated (fatal). Called only when `h->len == h->cap`: the queue engine (Queue.cpp)
// tests that itself, so that the test inlines into a design and this does not.
void rt_queue_grow(rt_queue* h, const rt_elem_ops* ops, uint64_t at, const void* elem, const rt_alloc_site* site);

// Append one element at its type's default value: what a write to element [$+1] does first
// (LRM 7.10.1). A queue at its bound stays as it is and reports the overflow (7.10.5).
// Returns whether the queue took the element.
uint32_t rt_queue_append_default(rt_queue* h, const rt_elem_ops* ops, uint64_t bound, const rt_alloc_site* site);

// Destroy the elements of a bounded queue past its limit and keep the first
// `bound + 1` (LRM 7.10.5: elements beyond the bound are discarded), then report the overflow at `site`
// (rt_queue_overflow_report). Called only when the queue exceeds its bound, for the same
// reason as rt_queue_grow: apply_bound (Sequence.h) tests that itself, and an overflow
// does not belong in the code a design inlines.
void rt_queue_drop_tail(rt_queue* h, const rt_elem_ops* ops, uint64_t bound, const rt_alloc_site* site);

// Report, at `site`, the element a bounded queue at its bound does not take (LRM 7.10.5).
void rt_queue_discard(const rt_queue* h, uint64_t bound, const rt_alloc_site* site);

// The run-time warning for a bounded queue that was handed more elements than it
// holds: `wanted` is how many the operation would have left in it, `bound` the `[$:N]`
// max index. Printed once per overflowing operation, never suppressed.
void rt_queue_overflow_report(const rt_alloc_site* site, uint64_t bound, uint64_t wanted, uint64_t now);

// Bounded-queue max size argument for the push helpers: `bound` is the `[$:N]`
// maximum index (max size N+1); 0 means unbounded (LRM 7.10.1, 7.10.5).
//
// An overflowing push keeps the first `bound + 1` elements, i.e. it always drops
// from the TAIL. The two directions therefore lose different elements, and the
// difference is deliberate rather than incidental:
//   - push_front lands the new element at the head, so the dropped one is the
//     old tail -- the end opposite the push.
//   - push_back lands the new element at the tail, so the dropped one is the
//     element just pushed: pushing onto a full bounded queue has no effect.
// The same rule governs insert(). LRM 7.10.5 discards the elements beyond the bound
// after any write, and 7.10.3 names the highest-numbered element for insert and
// push_front, so the tail is the end the LRM gives up.
//
// q.push_back(e) / q.push_front(e): append `elem` (a `stride`-byte element slot)
// to the tail / head, growing the ring as needed. `site` is the push's source
// location, for the report if the ring cannot be grown.
//
// Here and in rt_queue_insert, `elem` may be an element of `h` or lie inside one: it
// is copied before any slot is moved or freed.
void rt_queue_push_back(rt_queue* h, const rt_elem_ops* ops, uint64_t bound, const void* elem,
                        const rt_alloc_site* site);
void rt_queue_push_front(rt_queue* h, const rt_elem_ops* ops, uint64_t bound, const void* elem,
                         const rt_alloc_site* site);

// q.pop_back() / q.pop_front(): remove the tail / head element and RELOCATE it
// into `out` (a raw element slot whose prior contents must be unconstructed or
// already destroyed - ownership of the element's heap moves to `out`). On an
// empty queue `out` is left untouched (the caller pre-fills the default).
void rt_queue_pop_back(rt_queue* h, const rt_elem_ops* ops, void* out);
void rt_queue_pop_front(rt_queue* h, const rt_elem_ops* ops, void* out);

// q.insert(i, e): insert `elem` before position `i` (0 <= i <= len); out-of-range
// `i` is ignored. Honours the bound like a push. `site` locates the insert for
// an allocation-failure report.
void rt_queue_insert(rt_queue* h, const rt_elem_ops* ops, uint64_t bound, uint64_t i,
                     const void* elem, const rt_alloc_site* site);

// q.delete(i): remove the element at position `i` (0 <= i < len); out-of-range
// `i` is ignored.
void rt_queue_delete_idx(rt_queue* h, const rt_elem_ops* ops, uint64_t i);

// q.delete(): free the buffer and reset to the empty queue. Idempotent.
void rt_queue_delete_all(rt_queue* h, const rt_elem_ops* ops);

// dst = src: deep copy `src`'s elements into `dst`, linearised so dst->head
// == 0 (value semantics, LRM §7.10). A no-op when dst == src. `site` is the
// assignment's source location, for the report if the copy cannot be allocated.
void rt_queue_assign(rt_queue* dst, const rt_queue* src, const rt_elem_ops* ops, uint64_t bound,
                     const rt_alloc_site* site);
void rt_queue_assign_dynarr(rt_queue* dst, const rt_dynarr* src, const rt_elem_ops* ops, uint64_t bound,
                            const rt_alloc_site* site);

// dst = src: deep copy a QUEUE's elements into a dynamic array (LRM 7.5.1's
// resizeable assignment). `src` is ring-indexed (rt_queue), `dst` linear
// (rt_dynarr); the mirror of rt_queue_assign_dynarr above. `site` is the
// assignment's source location, for the report if the copy cannot be
// allocated.
void rt_dynarr_assign_queue(rt_dynarr* dst, const rt_queue* src, const rt_elem_ops* ops,
                            const rt_alloc_site* site);

// Move `src`'s buffer into `dst` (ownership transfer, LRM 7.10): destroy `dst`'s
// elements + buffer, take `src`'s, leave `src` empty. The nonblocking-assignment
// commit path (RHS deep-copied into `src` in the Active region). No-op if equal.
void rt_queue_move(rt_queue* dst, rt_queue* src, const rt_elem_ops* ops);

// Append `src`'s live elements at logical indices [lo, hi] (inclusive) onto
// `dst`, respecting `bound`. Materializes a queue slice `q[a:b]` (LRM §7.10.4)
// and the queue-typed operands of a concatenation `{q, e}` (a full-queue append
// passes lo = 0, hi = INT64_MAX; the range is runtime-clamped to [0, len-1], and
// lo > hi appends nothing). `dst` MUST NOT alias `src` — callers build into a
// fresh temp handle, so a self-referential `q = {q, e}` is safe. `site` locates
// the slice or concatenation for an allocation-failure report.
void rt_queue_append_range(rt_queue* dst, const rt_queue* src, const rt_elem_ops* ops,
                           uint64_t bound, int64_t lo, int64_t hi, const rt_alloc_site* site);
// The same from a dynamic array.
void rt_queue_append_dynarr(rt_queue* dst, const rt_dynarr* src, const rt_elem_ops* ops,
                            uint64_t bound, int64_t lo, int64_t hi, const rt_alloc_site* site);

// The same for a queue, whose positions are those of the ring's logical order.
void rt_queue_reverse(rt_queue* h, const rt_elem_ops* ops);
void rt_queue_sort(rt_queue*            h,
                   const rt_elem_ops*   ops,
                   const rt_dynarr*     keys,
                   const rt_scalar*     key,
                   uint32_t             descending,
                   const rt_alloc_site* site);
void rt_queue_shuffle(rt_queue* h, const rt_elem_ops* ops, uint64_t* rng);

// -- Associative-array key tables --
//
// How a struct, unpacked-array or container key becomes its key bytes
// (docs/design/containers.md, "Associative-array keys"). The backend emits one constant
// rt_key_table per key type, and rt_key_encode and rt_key_decode (runtime/AssocKey.cpp) are
// its two readers. A table lists the leaves of the key in declaration order, which is the
// order of their bytes; every number below is big-endian.
typedef struct rt_key_table rt_key_table;

enum {
    rt_key_field_bits   = 0, // an integral value in whole bytes, the sign bit flipped if signed
    rt_key_field_object = 1, // a class or event handle: its 64-bit identity number (Gc.h)
    rt_key_field_string = 2, // a u32 length, then the characters
    rt_key_field_dynarr = 3, // a u32 element count, then each element as `inner` says
    rt_key_field_queue  = 4, // the same, in the queue's logical order
    rt_key_field_assoc  = 5, // a u32 entry count, then per entry in key order a u32 key length,
                             // the map's own key bytes, and the value as `inner` says
    rt_key_field_group = 6,  // the several leaves of one array element, as `inner` says
};

typedef struct rt_key_field {
    uint32_t kind;
    // rt_key_field_bits only. A slot's first word is `word` bytes; it holds the `width` bits
    // of the value and, in a 4-state slot, `width` more above them that differ from the value
    // exactly in its x and z bits. `z_off` is the offset of the slot's z word, 0 for none.
    uint32_t width;
    uint32_t word;
    uint32_t z_off;
    uint32_t four_state;
    uint32_t is_signed;
    // The field repeats at `count` places in the key's storage, `stride` bytes apart.
    uint64_t            offset;
    uint64_t            count;
    uint64_t            stride;
    const rt_key_table* inner; // the containers and rt_key_field_group
    const rt_elem_ops*  ops;   // the containers: the descriptor of their element
    uint64_t            bound; // rt_key_field_queue: the `[$:N]` max index N, 0 for unbounded
} rt_key_field;

// Where keys are encoded. `data` is null until the first key. An encoder may write up to
// rt_key_buf_slack bytes beyond the last byte of the key.
constexpr uint64_t rt_key_buf_slack = 8;

typedef struct rt_key_buf {
    uint8_t* data;
    uint8_t* end;
} rt_key_buf;

struct rt_key_table {
    // Writes the bytes of the key stored at `key` to `buf`, from its start, and returns how
    // many there are, or -1 if the key has an x or z bit (LRM 7.8.4). `buf` has room for
    // `fixed_bytes` and rt_key_buf_slack more; the encoder makes any other room itself.
    int64_t (*encode)(const rt_key_table* t, const void* key, rt_key_buf* buf);
    const rt_key_field* fields;
    uint64_t            nfields;
    // The bytes the fields make, less what no table can say: a string's characters, a
    // container's entries and the places of a group.
    uint64_t fixed_bytes;
};

int64_t rt_key_encode(const rt_key_table* t, const void* key, rt_key_buf* buf);

// The two parts of an encoder that are always the runtime's. `grow` makes room for `bytes`
// more at `at` and returns where `at` moved to. `nested` encodes one place of a container or
// group field, returns the end of what it wrote, and sets `*unknown` if that has an x or z bit.
uint8_t* rt_key_buf_grow(rt_key_buf* buf, uint8_t* at, uint64_t bytes);
uint8_t* rt_key_encode_nested(const rt_key_field* f,
                              const void*         place,
                              rt_key_buf*         buf,
                              uint8_t*            at,
                              uint64_t*           unknown);

// Writes the key whose bytes are `bytes` to the storage at `key`, which holds a value of the
// key type already. `site` locates a failed allocation.
void rt_key_decode(const rt_key_table* t, const uint8_t* bytes, uint32_t len, void* key, const rt_alloc_site* site);

// -- `%p` (LRM 21.2.1.6) --
//
// What rt_format_p (runtime/Pattern.cpp) needs to know of a value's source type and of where
// its parts are stored. The backend emits these as constants, one per type that is printed.
typedef struct rt_print_type rt_print_type;

enum {
    rt_print_integral      = 0, // any packed value that prints as one number
    rt_print_real          = 1, // a double, or a float where `width` is 32
    rt_print_string        = 2, // an rt_string
    rt_print_handle        = 3, // a word that is zero for null
    rt_print_enum          = 4,
    rt_print_packed_struct = 5, // and an unpacked union, as a struct of its first member
    rt_print_tagged        = 6, // a tagged union
    rt_print_struct        = 7, // an unpacked struct
    rt_print_array         = 8, // a fixed-size unpacked array
    rt_print_dynarr        = 9,
    rt_print_queue         = 10,
    rt_print_assoc         = 11,
    rt_print_object        = 12, // a handle to a collected object, a class or event one
};

typedef struct rt_print_member {
    const char* name;
    // rt_print_struct: the member's byte offset. rt_print_packed_struct: its low bit.
    uint64_t             at;
    const rt_print_type* type;  // null for a void member of a tagged union
    const uint8_t*       value; // rt_print_enum: see rt_print_type::width
} rt_print_member;

struct rt_print_type {
    uint32_t kind;
    // Of a packed or real value. An enumerator's value is its 1 bits, its x or z bits and
    // its z bits, each in the whole bytes of `width` bits.
    uint32_t width;
    uint32_t is_signed;
    // Of a packed value in its own slot, as in rt_scalar.
    uint32_t               four_state;
    uint32_t               z_off;
    uint32_t               tag_bits; // rt_print_tagged
    uint64_t               count;    // members or enumerators; elements of a fixed array
    uint64_t               stride;   // from one element of an array or container to the next
    const rt_print_member* members;
    const rt_print_type*   elem; // of an array or container
    // rt_print_assoc. A key that is not a string is decoded with `key_table` into a slot
    // `key_ops` describes; for a string one both are null.
    const rt_print_type* key;
    const rt_key_table*  key_table;
    const rt_elem_ops*   key_ops;
    const char*          handle_name; // rt_print_handle
};

enum {
    rt_format_text  = 0, // the `%p` text
    rt_format_exact = 1, // bytes that differ wherever the value does, for $monitor to compare
    rt_format_name  = 2, // of an rt_print_enum, the enumerator's name, or "" for no member
};

// Write the value stored at `value` to `out` as `mode` says. `site` locates the format for an
// allocation-failure report.
void rt_format_p(rt_string*           out,
                 const void*          value,
                 const rt_print_type* type,
                 uint32_t             mode,
                 const rt_alloc_site* site);

// -- SystemVerilog associative arrays --
//
// The associative-array type (LRM §7.8/7.9): a runtime-sized key->value map. The
// value lives in a 16-byte caller-owned handle embedded in design state (same
// ownership model as the other containers): `impl` is null for the empty map,
// else points at a heap AssocMap (an ankerl map of normalized-key-bytes ->
// element slot bytes, plus a lazily-rebuilt sorted key index for ordered
// traversal). A key is an order-preserving byte string (docs/design/containers.md):
// the map hashes it, compares with memcmp and sorts lexicographically, whatever
// the key's type. Generated code makes the bytes of an integral or string key; the
// rt_assoc_*_raw functions make those of any other. Copies are eager deep copies;
// handles never share storage.
typedef struct rt_assoc {
    void* impl;
    // Relocation epoch: bumped by an entry-creating put / default_ptr and by
    // delete_key / delete_all / reset / assign / move. An element slot's address
    // is stable while its entry lives (the value buffer is separately owned), so
    // a plain overwrite of an existing key does not bump.
    uint64_t epoch;
} rt_assoc;

// a[key] read: pointer to the element slot for `key`; when the key is absent,
// the pattern default slot if one was set (LRM 7.9.11), else null (LRM 7.8: a
// read of an absent key does NOT create it — the backend materializes the
// element default). The pointer is valid until the next mutation of `h`.
void* rt_assoc_get_ptr(rt_assoc* h, const uint8_t* kptr, uint32_t klen);

// a[key] write: pointer to the element slot for `key`, creating the entry if
// absent. A created entry starts from the pattern default if a literal gave one,
// else from the element default (LRM 7.8.7). Valid until the next mutation.
// `site` locates the write for an allocation-failure report.
void* rt_assoc_put_ptr(rt_assoc* h, const rt_elem_ops* ops, const uint8_t* kptr, uint32_t klen,
                       const rt_alloc_site* site);

// Writable pointer to the array's pattern default slot (LRM 7.9.11's
// `'{default: v}`), creating and proto-initializing it on first use. The default
// is per-array state, not an entry: it is invisible to num/exists/first/next and
// survives a.delete(). `given` is nonzero for the value of a literal, and zero for
// the event that reads of absent keys share, which no entry starts from. Valid
// until the next mutation of `h`.
void* rt_assoc_default_ptr(rt_assoc* h, const rt_elem_ops* ops, int given, const rt_alloc_site* site);

// a.exists(key) -> 0/1 (LRM 7.9.1).
int rt_assoc_exists(rt_assoc* h, const uint8_t* kptr, uint32_t klen);

// 1 if the array has a default a literal gave it (LRM 7.9.11). The default rt_assoc_default_ptr
// makes for reads of absent event entries is not one.
int rt_assoc_default_given(const rt_assoc* h);

// a.delete(key): remove one entry if present (LRM 7.9.2). Idempotent.
void rt_assoc_delete_key(rt_assoc* h, const rt_elem_ops* ops, const uint8_t* kptr, uint32_t klen);

// a.delete(): destroy every entry, num -> 0. Keeps the pattern default, which
// LRM 7.9.11 makes independent of the array's contents. Idempotent.
void rt_assoc_delete_all(rt_assoc* h, const rt_elem_ops* ops);

// Destroy every entry AND the pattern default, resetting `h` to the empty map.
// Whole-array assignment (which replaces the default too) and teardown.
void rt_assoc_reset(rt_assoc* h, const rt_elem_ops* ops);

// a.num() / a.size(): entry count (LRM 7.9.5).
uint64_t rt_assoc_num(rt_assoc* h);

enum {
    rt_assoc_pair_none   = 0,
    rt_assoc_pair_found  = 1,
    rt_assoc_pair_differ = 2,
};

// One step of comparing `a` and `b`, neither of which changes between the steps. `*pos` is 0
// before the first and the runtime's from then on. Returns found and the element slots both
// arrays have for a key in `*va` and `*vb`, a key per step in no particular order; differ if
// the two do not have the same keys; none after the last key.
uint32_t rt_assoc_pair(const rt_assoc* a, const rt_assoc* b, uint64_t* pos, const void** va, const void** vb);

// a.first(k) / a.last(k) (LRM 7.9.3): write the min / max key's normalized span
// to *out_ptr / *out_len, return 1; return 0 for an empty map. The span points
// into the map's key storage — valid until the next mutation.
int rt_assoc_first(rt_assoc* h, const uint8_t** out_ptr, uint32_t* out_len);
int rt_assoc_last(rt_assoc* h, const uint8_t** out_ptr, uint32_t* out_len);

// a.next(k) / a.prev(k) (LRM 7.9.4): given the current key span, write the
// smallest key strictly greater (next) / largest strictly less (prev) to
// *out_ptr / *out_len, return 1; return 0 past the end. `cur` need not be a
// present key. The span points into the map's key storage.
int rt_assoc_next(rt_assoc* h, const uint8_t* cur_ptr, uint32_t cur_len, const uint8_t** out_ptr,
                  uint32_t* out_len);
int rt_assoc_prev(rt_assoc* h, const uint8_t* cur_ptr, uint32_t cur_len, const uint8_t** out_ptr,
                  uint32_t* out_len);

// dst = src: deep copy `src`'s entries into `dst` (value semantics, LRM §7.9).
// A no-op when dst == src. `site` locates the assignment for an
// allocation-failure report.
void rt_assoc_assign(rt_assoc* dst, const rt_assoc* src, const rt_elem_ops* ops, const rt_alloc_site* site);

// Move `src`'s map into `dst` (ownership transfer): destroy `dst`'s entries and
// pattern default, take `src`'s map, leave `src` empty. Both epochs advance. The
// nonblocking-assignment commit path. A no-op when dst == src.
void rt_assoc_move(rt_assoc* dst, rt_assoc* src, const rt_elem_ops* ops);

// The operations above for a struct, unpacked-array or container key: `key` is the address
// of the key's value and `t` its table. The key is encoded and looked up in one call, so its
// bytes are never the caller's to keep. A key with an x or z bit names no entry (LRM 7.8.6):
// get and put return null, exists returns 0, delete does nothing, next and prev return 0.
void* rt_assoc_get_raw(rt_assoc* h, const void* key, const rt_key_table* t);
void* rt_assoc_put_raw(rt_assoc*            h,
                       const rt_elem_ops*   ops,
                       const void*          key,
                       const rt_key_table*  t,
                       const rt_alloc_site* site);
int   rt_assoc_exists_raw(rt_assoc* h, const void* key, const rt_key_table* t);
void  rt_assoc_delete_raw(rt_assoc* h, const rt_elem_ops* ops, const void* key, const rt_key_table* t);

// Whether a key has no x or z bit.
int rt_assoc_key_valid(const void* key, const rt_key_table* t);

enum {
    rt_assoc_step_first = 0,
    rt_assoc_step_last  = 1,
    rt_assoc_step_next  = 2,
    rt_assoc_step_prev  = 3,
};

// a.first(k) / last / next / prev (LRM 7.9.4-7.9.7): returns 1 and writes the key found to
// `key`, or returns 0 and leaves `key` alone. `site` locates a failed allocation.
int rt_assoc_step_raw(rt_assoc* h, void* key, const rt_key_table* t, uint32_t step, const rt_alloc_site* site);

// $readmemh / $readmemb and $fread into an associative array of integral index (LRM 21.4.1,
// docs/LRM_NOTES.md 70): the elements the file's addresses name are created, and a number is
// loaded into the leaf of the element at its address, row-major (LRM 21.4.3). `handle` / `ops`
// are the array and its descriptor, `key_width` the index's width; `stride`, `width`,
// `inner` / `inner_dims` describe one element as rt_readmem describes a memory's leaves, the
// z plane `z_off` bytes into a slot. `alloc` locates the allocation of an element and `site`
// the load's reports. A load that names no start begins at address 0.
//
// rt_readmem_assoc `flags`: bit0=hex, bit1=has_start, bit2=has_finish, bit3=four_state,
// bit4=path_forward, bit5=narrow, bit7=signed index, bit8=names no array (a target that is
// invalid at run time: nothing is loaded), bit9=write, bit11 (see rt_readmem). A write puts an `@`
// line before each element whose index lies in the range and creates no element. Returns the
// number of leaves the load changed, an element it created counting as one.
uint32_t rt_readmem_assoc(const char*          path_buf,
                          uint32_t             path_len,
                          rt_assoc*            handle,
                          const rt_elem_ops*   ops,
                          uint32_t             key_width,
                          uint32_t             stride,
                          uint32_t             width,
                          uint32_t             z_off,
                          const int64_t*       inner,
                          uint32_t             inner_dims,
                          int64_t              start,
                          int64_t              finish,
                          uint32_t             flags,
                          const rt_alloc_site* alloc,
                          const rt_loc*        site);

// rt_fread_assoc `flags`: bit0=has_start, bit1=has_count, bit2=narrow, bit3=four_state,
// bit4=signed index, bit5=names no array, bit6=start has x or z. Returns the number of bytes
// read; a `start` the index type does not have reads nothing and warns, as rt_fread does for a memory.
int32_t rt_fread_assoc(int32_t              fd,
                       rt_assoc*            handle,
                       const rt_elem_ops*   ops,
                       uint32_t             key_width,
                       uint32_t             stride,
                       uint32_t             width,
                       uint32_t             z_off,
                       const int64_t*       inner,
                       uint32_t             inner_dims,
                       int64_t              start,
                       int64_t              max_count,
                       uint32_t             flags,
                       const rt_alloc_site* alloc,
                       const rt_loc*        site);

// -- SystemVerilog string objects --
//
// The dynamic `string` type (LRM §6.16). A string value lives in a fixed
// 32-byte caller-owned handle embedded in design state (same ownership model as
// rt_wheel): small strings are stored inline in the handle, larger ones spill
// to a heap buffer the handle owns. Copies are eager deep copies; handles never
// share storage. A handle must be constructed before any other call, by
// rt_string_init or by zeroing its 32 bytes (the empty string is all zero), and
// released with rt_string_deinit. Every operation that writes a
// destination handle requires it already constructed and reuses its existing
// capacity, so steady-state reassignment in a loop does not allocate. Every
// operation only READS its source handles, which is what lets the backend hand
// out a borrowed handle (rt_string_heap_flag) that owns nothing.
typedef struct rt_string {
    alignas(8) unsigned char storage[32];
} rt_string;

// Max inline (SSO) string length. One byte shorter than the 31 free bytes so
// byte[len] can always hold the NUL terminator (rt_string_data is a valid C
// string). See the SSO block in runtime/RuntimeInternal.h.
constexpr uint64_t rt_string_inline_cap = 30;

// The heap form of a handle: `rt_string_heap` fills bytes 0..23 and byte 31 holds
// rt_string_heap_flag (the inline form keeps its length there instead, below the
// flag). `ptr` addresses cap + 1 bytes, byte[len] being the NUL terminator. Shared
// with the backend, which builds a BORROWED handle in this form for a string value
// that needs storage of nobody's: an instance's path (ir Inst::Tag::InstPath) is a
// read-only handle over constant bytes, so reading it costs no init, copy or
// release. A borrowed handle is only ever a SOURCE operand (the `const rt_string*`
// parameters below); it is never initialized, written, moved or deinitialized.
constexpr unsigned char rt_string_heap_flag = 0x80;

struct rt_string_heap {
    char*    ptr;
    uint64_t len;
    uint64_t cap;
};

// Construct the empty string "" in caller-owned storage: 32 zero bytes. Never
// allocates.
void rt_string_init(rt_string* s);

// Release any heap buffer owned by `s`. The caller still owns the handle
// storage; `s` is left as a valid empty string, so deinit is idempotent.
void rt_string_deinit(rt_string* s);

// dst = src (deep copy). dst == src is a no-op. `site` locates the assignment
// for an allocation-failure report.
void rt_string_assign(rt_string* dst, const rt_string* src, const rt_alloc_site* site);

// Move `src` into `dst` (ownership transfer): release `dst`'s buffer, take
// `src`'s handle image, leave `src` a valid empty string. The
// nonblocking-assignment commit path, where the RHS was already deep-copied
// into `src` in the Active region. A no-op when dst == src.
//
// A string handle has no epoch: it is not indexable by a stable identity, so no
// interior pointer outlives an operation on it (a character `ref` is not
// expressible in SV).
void rt_string_move(rt_string* dst, rt_string* src);

// dst = the `n` bytes at `p`. `p` is a raw byte sequence, not NUL-terminated;
// it may alias dst's own buffer. `site` locates the assignment for an
// allocation-failure report.
void rt_string_assign_bytes(rt_string* dst, const char* p, uint64_t n, const rt_alloc_site* site);

// Length in bytes ($.len()). The empty string has length 0.
uint64_t rt_string_len(const rt_string* s);

// Pointer to the string's bytes, NUL-terminated at byte[len] so it is a valid C
// string (length via rt_string_len; embedded NULs make the C view stop early).
// Valid until the next mutation of `s`.
const char* rt_string_data(const rt_string* s);

// dst = parts[0] .. parts[n-1] concatenated. dst may appear among the parts
// (a = {a, b}); when its first occurrence is parts[0] the call appends in
// place with amortized growth, so repeated a = {a, chunk} is linear overall.
// `site` locates the concatenation for an allocation-failure report.
void rt_string_concat(rt_string* dst, const rt_string* const* parts, uint32_t n, const rt_alloc_site* site);

// dst = src repeated `count` times ({count{src}}); count == 0 yields "". The
// count crosses the ABI SIGNED (like rt_dynarr_new's): the multiplier may be a
// RUNTIME value under the LRM 11.4.12.1 string deviation (lower/Expr.cpp's
// Replication case), and a negative one must be seen as the negative the design
// wrote, not zero-extended into a huge request. Negative is refused with
// rt_string_repl_invalid. `site` locates the replication for the reports.
void rt_string_repl(rt_string* dst, const rt_string* src, int64_t count, const rt_alloc_site* site);

// A runtime replication multiplier holding an illegal value: negative
// (unknown == 0, `count` holds it) or x/z (unknown != 0, `count` is
// meaningless). LRM 11.4.12.1 requires a non-negative, non-x, non-z
// multiplier; zero is its one blessed edge case, so these two have no defined
// result and end the run with the located-fatal block (headline, source caret,
// simulation time). The x/z caller is JIT code (only it sees the planes); the
// negative caller is rt_string_repl itself.
[[noreturn]] void rt_string_repl_invalid(int64_t count, uint32_t unknown, const rt_alloc_site* site,
                                         uint64_t now);

// Lexicographic comparison in strcmp order over (bytes, then length): returns
// < 0, 0, or > 0. The LRM (§6.16.9) specifies only the sign.
int32_t rt_string_cmp(const rt_string* a, const rt_string* b);

// rt_string_cmp over ASCII-lowercased operands ($.icompare()).
int32_t rt_string_icmp(const rt_string* a, const rt_string* b);

// dst = src.substr(i, j): the bytes at positions i..j inclusive, or "" when the
// range is invalid (i < 0, j < i, or j >= len; LRM §6.16.8). `site` locates the
// substr call for an allocation-failure report.
void rt_string_substr(rt_string* dst, const rt_string* src, int32_t i, int32_t j, const rt_alloc_site* site);

// dst = src with ASCII letters upper/lowercased. dst may alias src. `site`
// locates the call for an allocation-failure report.
void rt_string_toupper(rt_string* dst, const rt_string* src, const rt_alloc_site* site);
void rt_string_tolower(rt_string* dst, const rt_string* src, const rt_alloc_site* site);

// s[i] = c ($.putc()): a no-op when i is out of range or (c & 0xff) == 0 — a
// string never contains a 0 byte (LRM §6.16.2).
void rt_string_putc(rt_string* s, int32_t i, uint32_t c);

// s[i] ($.getc()): the byte at i, or 0 when i is out of range (LRM §6.16.3).
uint32_t rt_string_getc(const rt_string* s, int32_t i);

// string'(value): `val` is the little-endian val plane of a packed value,
// plane_bytes(width_bits) long. Bytes are taken most-significant first and
// every 0x00 byte is dropped (LRM §6.16: the integral value converts as a
// string literal, and literal conversion removes \0 characters). X/Z bits are
// read as 0 — the caller passes the val plane only. `site` locates the cast for
// an allocation-failure report.
void rt_string_from_packed(rt_string* dst, const uint8_t* val, uint32_t width_bits, const rt_alloc_site* site);

// -- Stream buffers (LRM 11.4.14, Stream.cpp) --
//
// A stack of bit buffers. rt_stream_begin pushes an empty one, rt_stream_end pops it, and the
// others work on the top one. A packed value is put and read as an array of one element, in the
// layout it is stored in.
void     rt_stream_begin(const rt_alloc_site* site);
void     rt_stream_end(void);
uint64_t rt_stream_length(void);
void     rt_stream_put_string(const rt_string* str, const rt_alloc_site* site);
// Appends the `count` bytes of the stream from bit `pos` to the string, without the zero ones
// (LRM 6.16).
void rt_stream_fill_string(rt_string* dst, uint64_t pos, uint64_t count, const rt_alloc_site* site);
// The elements of an array of packed values as they lie in memory, `stride` bytes apart. Each
// starts with a little-endian integer of `width` bits, or for a 4-state element one of 2 * width
// bits with `must` below `may`, and has a z word `z_off` bytes in, or none if `z_off` is 0.
//
// An array is `size` elements of a ring of `cap` elements at `data`, from slot `head` on. A
// contiguous one has head 0 and cap `size`. `first` and `count` name a run of its positions, which
// may reach past either end of it.
//
// Appends the elements of the run, those outside the array with the value of a read outside it
// (LRM 7.4.5).
void rt_stream_put_array(const uint8_t*       data,
                         uint64_t             head,
                         uint64_t             cap,
                         uint64_t             size,
                         int64_t              first,
                         uint64_t             count,
                         uint64_t             stride,
                         uint32_t             width,
                         uint32_t             z_off,
                         uint32_t             four_state,
                         const rt_alloc_site* site);
// Overwrites the elements of the run that the array has with consecutive bits of the stream, each
// element of the run having `width` of them from bit `pos` on, whether it is there or not. Bits
// past the end of the stream are zero. A 2-state element takes `must`, so an x or z bit of the
// stream reads as 0, and `two_state` says that a 4-state one is filled as from such a reading.
void     rt_stream_fill(uint64_t pos,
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
                        uint32_t two_state);
void     rt_stream_reorder(uint32_t slice, const rt_alloc_site* site);
// Keeps the first `bits` bits of the top buffer, which holds as many, and undoes the reversal of
// `slice`-bit blocks in them.
void rt_stream_undo(uint64_t bits, uint32_t slice, const rt_alloc_site* site);
// Appends the top buffer to the one below it, and pops it.
void rt_stream_join(const rt_alloc_site* site);

// Appends `n` bytes, zero ones included.
void rt_string_append_bytes(rt_string* dst, const char* bytes, uint64_t n, const rt_alloc_site* site);

// Append one byte to `dst`, a zero byte included: an element of an unpacked array of byte
// being read as text. Such a string is only a format argument (LRM 21.2.1.7).
void rt_string_append_byte(rt_string* dst, uint32_t c, const rt_alloc_site* site);

// Packed-integral cast of a string: writes the little-endian val plane of the
// result into `out`, which is plane_bytes(width_bits) long. Characters pack
// most-significant first, right-justified: truncated on the left when the
// string is longer than the width, zero-filled on the left when shorter
// (LRM §6.16).
void rt_string_to_packed(const rt_string* s, uint8_t* out, uint32_t width_bits);

// s.atoi() / s.atohex() / s.atooct() / s.atobin() (LRM §6.16.9): scan the leading
// digits and '_' separators of s in `base` (10, 8, 16 or 2), stopping at the first other
// character or the end of s; no digit gives 0. No leading whitespace or sign: the LRM
// excludes them. The result is the low 32 bits, as the 4-state planes `must`, `may`
// and `z`. In bases 2, 8 and 16, x, X, z, Z and ? are digits of unknown bits (LRM 5.7.1);
// base 10 has none.
void rt_string_atoi_base(const rt_string* s, int32_t base, uint32_t* must, uint32_t* may, uint32_t* z);

// s.atoreal() (LRM §6.16.10): the value of the real number `s` begins with, 0.0 if
// there is none. Unlike the atoi family it accepts leading white space and a sign
// (docs/LRM_NOTES.md, note 89).
double rt_string_atoreal(const rt_string* s);

// dst = sign + magnitude of `i` in the given base, lowercase digits (LRM
// §6.16.11-6.16.14; inverse of atoi/atohex/atooct/atobin). `i`'s x/z bits are
// read as 0 by the caller before this call, the same must-plane convention as
// StrFromPacked. `site` locates the conversion for an allocation-failure report.
void rt_string_itoa(rt_string* dst, int32_t i, const rt_alloc_site* site);
void rt_string_hextoa(rt_string* dst, int32_t i, const rt_alloc_site* site);
void rt_string_octtoa(rt_string* dst, int32_t i, const rt_alloc_site* site);
void rt_string_bintoa(rt_string* dst, int32_t i, const rt_alloc_site* site);

// dst = ASCII representation of r at full round-trip precision (LRM
// §6.16.15; inverse of atoreal). `site` locates the conversion for an
// allocation-failure report.
void rt_string_realtoa(rt_string* dst, double r, const rt_alloc_site* site);

// -- Coroutine frame allocation --
//
// Each process lowers to an LLVM coroutine; its frame is allocated through these
// hooks (wired into the coro.alloc / coro.free pattern) so the sim owns frame
// memory rather than libc. Today they are thin malloc/free wrappers; a later swap
// to a pool/arena is transparent to codegen. The optimizer elides the allocation
// entirely for processes whose frame can live on the caller's stack.
void* rt_alloc(uint64_t size);
void  rt_free(void* p);

// -- Named event objects (LRM 15.5) --
//
// An event variable holds a handle: the address of an event OBJECT, or 0 for
// `null`. LRM Table 6-7 gives an event's default initial value as "New event", so
// EVERY event-typed storage location is bound to a fresh object when that storage
// comes into existence -- a declared variable, an unpacked-array element, a struct
// member, a class property, an automatic local, a container element.
//
// An object is a collected object (Gc.h), which is LRM 15.5.5.2's reclamation: it
// lives while a variable, a parked waiter, or one of the runtime's own records
// (a pending `->> e`, a `->> #d e` timer, a `->> @(x) e` subscription, the dump)
// names it. Design state, class bodies, containers and frames name it the way
// they name a class object; the runtime's records are roots of their own.
typedef struct rt_event {
    const void* vptr;      // names the collector's trace map, as a class object's does
    uint64_t    last_trig; // tick of the last fire; UINT64_MAX == never triggered
    void*       waiters;   // intrusive waiter-list head
    void*       next_pend; // next event a collection triggers
    int32_t     vcd;       // dump-var index, or -1
    uint32_t    trig;      // dense id as a `<= @e` / `->> @(e)` control; 0 until it is one
    uint8_t     pending;   // on that chain
} rt_event;

// -- Run start (the process-global reset seam) --
//
// Every process-global growable pool back to power-on. The backend emits one call
// at the very top of the design's main, before anything can allocate, so a host
// that runs more than one design per process starts each run from the state the
// first one saw: ir::run_jit (src/ir/Jit.cpp) builds a fresh LLJIT per design and
// clotho_test drives thousands of them through a single process. Without it the
// leftovers are not merely untidy -- an update that waits for a trigger id the
// next design reuses would run the code of the dead module, an unclosed $fopen keeps its channel bit until $fopen runs
// out of channels, and the unseeded $random stream is only deterministic for the first design in the process.
//
// This is rt_gc_init's rule (Gc.cpp:2984-2987) applied to the rest of the
// runtime: reset at the START of a run, never at shutdown, so a finished run
// leaves a readable oracle behind for the harness that just ran it.
//
// `event_pend_head` is the address of the head of the chain of events that a collection
// triggers (clotho.event_pend_head), a JIT global, so it is passed anew on every run; the
// collector reads the chain through it. `trigger_event` performs a record of rt_nba_event
// (rt_nba_kind::commit), null if the design has no `->>`. rt_run_init's own definition lists what it resets and what it
// deliberately does not.
void rt_run_init(void* event_pend_head, void* (*trigger_event)(void* rec, void* end));

// Allocate a fresh event object; returns its handle. Like any allocation of a
// collected object it may collect first, so the caller's other handles must be
// where the collector looks.
uint64_t rt_event_new(void);

// -- Process control blocks (the `process` class, LRM 9.7) --
//
// One block per THREAD -- a process body or a fork child, never a task activation
// (a task runs in its caller's thread, so `process::self()` inside one names the
// caller). It carries the status word LRM 9.7's `status()` reports, the threads
// waiting for it, the descendant tree `kill` and `disable fork` walk, and the
// count of children `wait fork` waits for.
//
// Two storage tiers, because only one of them is dynamic: a statically created
// process gets a slot in the backend's `clotho.proc_pcb` array (there are exactly
// `nproc` of them, known at compile time), while a fork child -- unbounded, since a
// `join_none` in a loop spawns one per pass -- takes a block from the chunked pool
// here. Chunks never move, so a block pointer stays valid across pool growth while
// a thread is parked on it, exactly as the event pool guarantees.
//
// A block outlives its thread while a `process` object still names it, because
// LRM 9.7 lets a program read `FINISHED` / `KILLED` after the fact and `kill` the
// descendants. It also stays in the tree as long as it has children and something
// can name it (see `rt_proc_thread_done`). See docs/design/processes.md.
typedef struct rt_proc {
    // LRM 9.7 `state` in bits 0-2, flags above (RT_PROC_* below).
    uint32_t ctl;
    // 1 while the block is in the tree for its thread (live, or completed and still
    // holding children), plus 1 while a `process` object names this block. A pooled
    // block returns to the freelist when it reaches 0.
    uint32_t refs;
    // The activation-node stack whose head is the frame this thread is parked in,
    // which is what `kill` claims. A frame is on it from its start to its end.
    void* acts;
    // `await` waiter list head: frame-resident nodes in the awaiting threads.
    void* waiters;
    // Reserved: this thread's xoshiro256++ state (srandom / get_randstate).
    void* rng;
    // The frame-resident node of this thread while it is parked in `wait fork`, else null.
    void* fork_waiter;
    // Weak memo: the `process` object naming this block, or null. Weak so a handle
    // the program has dropped can be collected; the object's finalizer clears it.
    void* obj;
    // Descendant tree. `parent` is the thread that forked this one, unless that
    // thread's block has left the tree (RT_PROC_ADOPTED).
    struct rt_proc* parent;
    struct rt_proc* first_child;
    struct rt_proc* next_sib;
    struct rt_proc* prev_sib;
    // Scratch chain of the blocks one `kill` marked, so the walk that marks a
    // subtree (here, plain memory work) and the force-wake that follows it
    // (generated code, because it touches the scheduler rings) can be separate.
    struct rt_proc* next_marked;
    // Children this thread forked that have not completed, which `wait fork` waits for.
    uint32_t live_children;
} rt_proc;

// LRM 9.7 `process::state`, the values slang's synthesized enum assigns.
enum {
    RT_PROC_FINISHED  = 0,
    RT_PROC_RUNNING   = 1,
    RT_PROC_WAITING   = 2,
    RT_PROC_SUSPENDED = 3,
    RT_PROC_KILLED    = 4,
    // Mask of the state field within `ctl`.
    RT_PROC_STATE_MASK = 7,
    // Set on a block that lives in the backend's static array, so it is never
    // returned to the pool freelist however its reference count moves.
    RT_PROC_STATIC = 1u << 8,
    // `kill` (or `disable fork`) has been requested on this thread: it aborts at its
    // next poll point, which is right after whatever park it is sitting in.
    RT_PROC_ABORT = 1u << 9,
    // The thread was woken while SUSPENDED, so the wake it was waiting for has
    // already happened: `resume` must schedule it rather than leave it parked (LRM
    // 9.7 -- "if the wait condition is now true or the original delay has transpired,
    // the process is scheduled ... in the current time step").
    RT_PROC_WAKE_PENDING = 1u << 10,
    // The thread suspended ITSELF, so there is no source that could wake it at all
    // and only `resume` can.
    RT_PROC_SELF_PARKED = 1u << 11,
    // `parent` did not fork this thread: its creator's block left the tree and it
    // moved up, so `parent` does not count it in `live_children`.
    RT_PROC_ADOPTED = 1u << 12,
    // Another thread could already have read WAITING off this thread, so its next
    // park is no change of state to tell a wait on `status()` about. Generated code
    // sets and clears it; the runtime only preserves it.
    RT_PROC_SEEN_WAIT = 1u << 13,
    // The task activation that last returned in this thread was ended by a `disable`. Set and
    // cleared by the epilogue of a task some `disable` names, so a fork branch that is
    // directly that task can tell its thread was terminated (LRM 9.6.3). Generated code only.
    RT_PROC_DISABLED_TASK = 1u << 14,
    // The thread has completed and the block is still in the tree for it: it has
    // children that something can still reach through it.
    RT_PROC_DONE = 1u << 15,
};

// A pooled block for a fork child, linked in as a child of `parent` (which may be
// null for a thread with no parent). Starts RUNNING with one reference.
void* rt_proc_alloc(void* parent);

// Mark `pcb`'s whole live subtree for abort (LRM 9.7 `kill` ends the process "and
// all its descendants", 9.6.3 says the same for `disable fork`) and return them as a
// chain through `next_marked`. `with_self` is 0 for `disable fork`, which kills the
// descendants but not the caller. A thread that has already completed is skipped.
// Generated code then force-wakes each one exactly once.
void* rt_proc_mark_kill(void* pcb, uint32_t with_self);
// The same for each of the `n` blocks at `pcbs`, as one chain: a program instance's
// `initial`s (LRM 24.3, 24.7).
void* rt_proc_mark_kill_list(void* const* pcbs, uint32_t n, uint32_t with_self);

// End `pcb`'s thread: set FINISHED (or KILLED when an abort was marked). Returns the
// `await` waiter list head, which generated code walks (the wake pushes onto a
// codegen-owned ring, so the runtime cannot do it), and clears it.
//
// `fork_waiter_out` receives the node of the parent parked in `wait fork` when this
// was the last of its children to complete (LRM 9.6.1: the immediate ones), else null.
void* rt_proc_complete(void* pcb, void** fork_waiter_out);

// The completed thread is done with its block. The block leaves the tree when it has
// no children. It stays while it has some and a `process` object names it, since
// `kill` on that handle ends them (LRM 9.7); when nothing names it, they move to its
// parent, which `disable fork` and `kill` higher up reach them through (LRM 9.6.3).
// So a chain of threads that each fork the next and end holds no blocks for the
// ended ones. A static block is never freed and keeps its children.
void rt_proc_thread_done(void* pcb);

// Take / drop the reference a `process` object holds on the block it names. The
// drop runs from the object's finalizer: `obj` is the object being reclaimed, and
// the block's weak memo of it is cleared so a later `self()` mints a fresh object.
void rt_proc_obj_retain(void* pcb);
void rt_proc_obj_release(void* pcb, void* obj);

// Pooled blocks carved out of the chunk pool so far: a high-water mark, since a
// released block returns to the freelist rather than to the allocator. Bounded
// across a loop of fork children exactly when their blocks are released.
uint32_t rt_proc_pool_blocks(void);

// LRM 9.7 makes `p.await()` on the current process an error; the check is dynamic
// (the target is a handle value), so this is its located fatal.
[[noreturn]] void rt_proc_await_self(const rt_loc* site, uint64_t now);

// Random stability (LRM 9.7, 18.14): a thread's generator state as a string, and back.
// The format is implementation-defined and only has to round-trip through
// set_randstate on the same implementation -- 64 lowercase hex digits, the four
// xoshiro256++ words most-significant word first.
void rt_proc_randstate_get(rt_string* dst, const void* rng, const rt_alloc_site* site);
// LRM 18.14.4 leaves a string that did not come from get_randstate undefined; clotho
// reports it rather than silently seeding something arbitrary.
void rt_proc_randstate_set(void* rng, const rt_string* s, const rt_loc* site, uint64_t now);
// The report for such a string.
[[noreturn]] void rt_proc_randstate_bad(const rt_loc* site, uint64_t now);

// -- Timing wheel --
//
// The wheel (src/runtime/Wheel.h) is the design's event scheduler, surfaced here behind
// a C ABI. Tick values are an abstract uint64 the wheel never interprets; the
// design owns the mapping from simulation time to ticks. The fired-timer
// context is a single opaque pointer the design threads through tick().

// Opaque inline storage for a wheel, owned by the caller. The design declares an
// rt_wheel (typically on the stack), hands it to rt_wheel_init, and tears it down
// with rt_wheel_deinit — no heap allocation. The byte block is sized and aligned to
// hold the concrete clotho::Wheel (both checked in runtime/RuntimeInternal.h); the design never
// inspects it.
typedef struct rt_wheel {
    alignas(8) unsigned char storage[9216];
} rt_wheel;

// Intrusive timer node the design embeds inside an owning awaiter and recovers
// via offsetof. Layout mirrors clotho::Timer (asserted in runtime/RuntimeInternal.h); the
// design never reads these fields, it only hands the node back to the wheel.
typedef struct rt_timer {
    // Intrusive slot-list link. Unspecified unless linked into a slot.
    struct rt_timer* next;
    // Type-erased expiry callback. Set by rt_wheel_schedule, re-typed on fire.
    void (*on_expire)();
} rt_timer;

// Expiry callback: invoked as on_expire(timer, ctx) when `timer` fires, where
// `ctx` is the pointer passed to the rt_wheel_tick that fired it.
typedef void (*rt_timer_fn)(rt_timer* timer, void* ctx);

// Construct a wheel in caller-owned storage, starting at tick zero. Pair with
// rt_wheel_deinit.
void rt_wheel_init(rt_wheel* wheel);

// Tear down a wheel constructed by rt_wheel_init, releasing its overflow heap. The
// caller still owns the rt_wheel storage and any timer nodes linked into it.
void rt_wheel_deinit(rt_wheel* wheel);

// Current tick. Starts at zero, advances only through rt_wheel_tick.
uint64_t rt_wheel_now(const rt_wheel* wheel);

// Zero-delay oscillation guard: a single time instant activated more than the
// delta-cycle limit of processes without the active queue draining. Prints a
// FATAL diagnostic and ends the simulation (never returns). Reads `now` from the
// wheel itself, so the JIT'd drain loop passes only the wheel pointer.
[[noreturn]] void rt_oscillation_abort(const rt_wheel* wheel);

// Scheduler queue overrun: more entries were live at one instant than the
// statically sized buffer holds, so the next push would overwrite a live one.
// Prints a FATAL diagnostic naming the buffer and ends the simulation (never
// returns). `ring` selects the buffer (RT_RING_*, LRM 4.4.2) and `capacity` is that
// buffer's slot count. Only a miscomputed capacity can reach
// this -- see the sizing arguments in ensure_active_queue and wait_counts.
enum {
    RT_RING_ACTIVE      = 0,
    RT_RING_REACTIVE    = 1,
    RT_RING_INACTIVE    = 2, // the `#0` batch
    RT_RING_RE_INACTIVE = 3,
    RT_RING_EVENT_WAIT  = 4,
    RT_RING_COUNT
};
[[noreturn]] void rt_ring_overflow(uint32_t ring, uint32_t capacity);

// An exported task (LRM 35.8) driven from a DPI import did not complete in zero
// time: it executed a delay, event control or `wait`, so its coroutine suspended
// while a native C frame sat between it and the scheduler. Parking that C frame
// needs the stack handoff of DPI-task phase T2, which is not implemented, so this
// prints a FATAL naming the task and ends the simulation (never returns).
// `name` is the exported task's c_identifier.
[[noreturn]] void rt_dpi_export_task_suspended(const char* name);

// An exported task was reached from C with no imported-TASK frame live -- either
// from inside an imported FUNCTION, or from C that no DPI import call reached at
// all. LRM 35.8: "It is never legal to call an exported task from within an
// imported function. This semantics is identical to native SystemVerilog
// semantics, in which it is illegal for a function to perform a task enable."
// Prints a FATAL naming the task and ends the simulation (never returns).
[[noreturn]] void rt_dpi_export_task_no_task_frame(const char* name);

// An export thunk that several scopes share (LRM 35.4) was called from C while the
// current scope (LRM 35.5.3) is none of the scopes that export it: there is no instance
// to run, and picking the first would answer for the wrong one. Prints a FATAL naming
// the exported c_identifier `name`, the scope C was in and `exporters` (every scope
// that does export it, with the declaration) and ends the simulation (never returns).
[[noreturn]] void rt_dpi_export_no_scope(const char* name, const char* exporters);

// Link `timer` to fire at absolute tick `deadline` (must be > rt_wheel_now),
// calling `on_expire(timer, ctx)` when it fires.
void rt_wheel_schedule(rt_wheel* wheel, rt_timer* timer, uint64_t deadline, rt_timer_fn on_expire);

// Like rt_wheel_schedule but the deadline is `rt_wheel_now + delay`, computed
// runtime-side so a #delay crosses the C ABI once instead of twice. `delay`
// must be > 0 (a #0 never reaches the wheel — it parks in the inactive queue).
// The sum saturates at the last instant, 2**64 - 1, so a delay past the end of
// time is never wrapped into the past; at the last instant itself it arms nothing.
void rt_wheel_schedule_rel(rt_wheel* wheel, rt_timer* timer, uint64_t delay, rt_timer_fn on_expire);

// Jump to the next non-empty tick and fire its timers in list order, passing
// `ctx` to each callback. A no-op on an idle wheel. A node is unlinked before
// its callback runs, so a callback may re-schedule it.
void rt_wheel_tick(rt_wheel* wheel, void* ctx);

// rt_wheel_tick plus an occupancy check folded into one call: advance and fire if
// any timer is scheduled and return non-zero, else return zero. Lets the sim loop
// cross the ABI boundary once per timestep and skips a separate occupancy scan
// (advance already reports emptiness).
//
// This is also where a run ends from outside the design, because the step that
// just settled is complete (its dump sample is taken) and the next has not
// started. A pending SIGINT, or a next step past the stop time rt_run
// armed, returns zero WITHOUT advancing, which the sim loop reads as an idle
// wheel; rt_sim_run then tells the ends apart.
int rt_wheel_advance(rt_wheel* wheel, void* ctx);

// -- Updates that wait (LRM 9.4.5, 10.3.3, 15.5.1) --
//
// The update of `x <= #d v` or `x <= @e v` is created when the delay ends or the event occurs, but
// its value and target are those of the moment the statement executed. So the statement fills a
// record of the log at once, in a block of its own, and the release adds it to the log. Updates
// released at one moment, which is one tick of the wheel or one occurrence of an event, are
// performed in the order their statements executed (docs/LRM_NOTES.md, note 51).

// Room for a record of `size` bytes (rt_nba_kind::size) that will wait for up to `events` events.
// The caller fills the record, then hands it to one of the next three.
void* rt_nba_wait(uint32_t size, uint32_t events);

// Releases `rec` in `ticks` from now, and if that is 0 now.
void rt_nba_after(rt_wheel* wheel, void* rec, uint64_t ticks);

// Releases `rec` at the `count`th occurrence of the trigger `id`, or of any of `ids`, and if the
// count is 0 now.
void rt_nba_on(void* rec, uint64_t count, uint32_t id);
void rt_nba_on_any(void* rec, uint64_t count, const uint32_t* ids, uint32_t n);

// The same for `->> #d e` and `->> @(x) e`. A null `event` waits for nothing.
void rt_nba_event_after(rt_wheel* wheel, uint64_t event, uint64_t ticks);
void rt_nba_event_on(uint64_t event, uint64_t count, uint32_t id);

// Trigger `id` occurred. An occurrence that fires several triggers is one moment, which the
// caller starts with rt_nba_moment.
void rt_nba_trigger(uint32_t id);
void rt_nba_moment(void);

// Around the evaluation of an event net, whose change is of the moment its operand changed. The
// evaluation can change other variables, which are moments of their own.
uint32_t rt_nba_net_enter(void);
void     rt_nba_net_changed(void);
void     rt_nba_net_leave(uint32_t outer);

// A trigger id names one of two things. Without RT_TRIG_EVENT it is the backend's
// dense (signal, edge) id, fired from both signal wake paths (a blocking store and
// an NBA commit). With RT_TRIG_EVENT, the low bits are the id of a named event
// OBJECT (rt_event::trig), fired wherever that object is triggered (`-> e`, and
// the NBA-region service of `->> e`): an event wakes through its object, not
// through a value change, and the record waits on the object its variable named
// when the statement executed (LRM 15.5.5.1). An id is its object's for as long as
// the object is reachable. The collector drops what waits on an event it did not
// reach and only then hands the id out again, so the key cannot go stale.
enum { RT_TRIG_EVENT = 0x80000000u };

// The trigger id of the event object at `obj`: RT_TRIG_EVENT | its id, which the
// first call assigns. A fire reads rt_event::trig directly and skips an object
// that was never a control. The caller registers on the id before anything
// allocates a collected object.
uint32_t rt_event_trig_id(void* obj);

// How many event objects hold a trigger id now.
uint32_t rt_event_control_count(void);

// -- Inertial continuous-assignment delay (`assign #d lhs = rhs`, LRM 10.3.3) --
//
// On each RHS change the backend loads the site's persistent pending-value
// buffer and the target net's current value, compares both against the fresh
// RHS with its own `icmp eq` (arbitrary width, no size limit — the runtime
// never interprets value bytes, only bookkeeps epoch/pending state), and asks
// rt_inertial_decide whether (and with what epoch) to arm a detached store.
// Inertial (pulse-rejecting) semantics: a change that supersedes a still-
// pending store cancels it (epoch bump), so a pulse narrower than the delay
// never propagates.

// Return site `idx`'s persistent pending-value buffer, allocating it to
// `nbytes` on the first call. A site's width is fixed after elaboration, so
// every later call for the same `idx` passes the same `nbytes` and returns the
// same pointer — one allocation per site, none after warm-up. The backend
// stores the freshly-armed value's planes here (see rt_inertial_decide) and
// loads them back next time to build `same_as_pending`.
void* rt_inertial_buf(uint32_t idx, uint32_t nbytes);

// Decide the inertial action for site `idx`. `same_as_pending` is the
// backend's own 4-state-exact (`===`) compare of the fresh RHS against the
// buffer rt_inertial_buf returned (mm && z planes, nonzero when equal); it is
// only consulted when a store is already pending, so a stale/uninitialized
// buffer before the first arm is never read here. `same_as_cur` is the same
// compare against the target net's current value. Both are plain 0/1 flags,
// not C++ `bool`, to keep the JIT call's LLVM parameter types an exact match
// for the native ABI. Returns 0 to arm nothing (either a store to the same
// value is already pending — keep its timer — or the new value already
// equals the net), else the non-zero epoch the caller must stamp on the armed
// record; the caller is then responsible for storing the new planes into the
// rt_inertial_buf buffer before arming.
uint64_t rt_inertial_decide(uint32_t idx, uint32_t same_as_pending, uint32_t same_as_cur);

// Performs the update `rec` holds (rt_nba_wait) in `ticks` from now if `epoch` is then still that of
// the site. An update of a continuous assignment is not a nonblocking one: that of a tick is
// performed by rt_inertial_commit, before any process runs. One without a delay waits in the log.
void rt_inertial_after(rt_wheel* wheel, void* rec, uint64_t ticks, uint32_t idx, uint64_t epoch);
void rt_inertial_commit(void);

// -- DPI-C packed-vector marshalling (LRM 35.5.6) --
//
// Convert Clotho's must/may/z planes (each chunked to uint32) to/from the DPI
// canonical svLogicVecVal — an array of {aval, bval} 32-bit chunks. Per bit:
// aval = value-or-X, bval = unknown-or-Z, so
//   aval = may & ~z ,  bval = must ^ may
// and inversely must = aval & ~bval, may = aval | bval, z = bval & ~aval.
// `nchunks` = ceil(width/32); `out`/`in` is the flat svLogicVecVal (2*nchunks
// uint32). The 2-state form (svBitVecVal) needs no helper — the value plane
// chunked is already the canonical layout.
void rt_dpi_pack_logicvec(const uint32_t* must, const uint32_t* may, const uint32_t* z,
                          uint32_t nchunks, uint32_t* out);
void rt_dpi_unpack_logicvec(const uint32_t* in, uint32_t nchunks, uint32_t* must, uint32_t* may,
                            uint32_t* z);
// The copies of an open array that a DPI call makes. They have names of their own because a design
// can import the C library's malloc, free or memcmp (LRM 35.5.4), whose names it then declares.
// The memory is zeroed, so what C leaves unwritten in an `output` reads as 0.
void*    rt_dpi_oa_alloc(uint64_t bytes);
void     rt_dpi_oa_free(void* p);
uint32_t rt_dpi_oa_differs(const void* a, const void* b, uint64_t bytes);

// Copies n elements of a descending open array (LRM H.7.3) between storage and the C copy: element
// k of `src` goes to element n-1-k of `dst`. Both ends are strided, `elem_bytes` each.
void rt_dpi_oa_reverse_copy(void*       dst,
                            uint32_t    dst_stride,
                            const void* src,
                            uint32_t    src_stride,
                            uint32_t    n,
                            uint32_t    elem_bytes);

// Flatten a queue's ring buffer into a heap buffer for a DPI open-array call (LRM 7.7),
// and copy the buffer back after an `inout` call. Empty queues return nullptr.
void* rt_dpi_oa_queue_pack(const rt_queue* q, uint32_t elem_bytes);
void  rt_dpi_oa_queue_unpack(rt_queue* q, const void* buf, uint32_t elem_bytes);

// Copy a NUL-terminated C string into an SV string handle — the copy-out for a
// DPI import that returns `string` (LRM 35.5.6). The C retains ownership of `p`;
// a null `p` yields the empty string. (An SV string argument passed to C needs no
// helper — rt_string_data() is already a valid C `const char*`.) `site` locates
// the DPI return for an allocation-failure report.
void rt_dpi_str_out(rt_string* dst, const char* p, const rt_alloc_site* site);

// Register one DPI scope (LRM 35.5.3) for the svScope API: the hierarchical name of a
// top, of an instance or generate block that exports a subroutine or declares a
// `context` import, or of a package or `$unit` that does, at its position `index` in
// the design's scope order (the tops first). Called from main, once per scope, when
// the design uses DPI. `index == 0` clears the table first (so a fresh simulation in the
// same process starts with no stale user data) and the scope registered there becomes
// the default svGetScope returns.
// Implemented in Svdpi.cpp alongside svGetScope / svSetScope / svGetUserData.
void rt_svdpi_scope_register(const char* name, uint32_t name_len, uint32_t index);

// The current DPI scope (LRM 35.5.3): the one svGetScope answers, svSetScope changes
// and an export that several scopes share dispatches on. A call of a `context` import
// makes its declaration scope current for the call's duration: rt_svdpi_scope_enter
// makes the scope registered at `index` current and returns the scope it replaced, and
// rt_svdpi_scope_leave puts that one back when the call returns, whatever svSetScope
// the C did. rt_svdpi_scope_index is the registration index of the current scope, for
// the dispatch, and UINT32_MAX when none is current (C gave svSetScope a null).
// rt_svdpi_scope_name is its name for a diagnostic, null when none is current.
void*       rt_svdpi_scope_enter(uint32_t index);
void        rt_svdpi_scope_leave(void* previous);
// Warns for each loaded DPI library that defines a function of the C API (DpiCheck.cpp).
void        rt_svdpi_check_libraries(void);
uint32_t    rt_svdpi_scope_index(void);
const char* rt_svdpi_scope_name(void);

// -- DPI open arrays (LRM 35.5.6.2) --
//
// Clotho's backing for a 1-D svOpenArrayHandle: the JIT builds one per call and
// the svdpi accessors (Svdpi.cpp) read it. `data` points at the elements in C order, the
// element of lowest index first (H.7.3): the design array itself for a zero-copy 2-state
// (named-scalar) element of an ascending range, or a marshaled contiguous buffer otherwise.
typedef struct rt_svopen {
    void*    data;
    int32_t  left;
    int32_t  right;
    uint32_t nelem;
    uint32_t elem_bytes; // C stride per element (data buffer)
    uint32_t elem_width; // element bit width
    uint32_t is_logic;   // 4-state element (svLogicVecVal) vs 2-state (svBitVecVal)
} rt_svopen;

// The element pack/unpack marshal is emitted inline as LLVM IR at the DPI call site
// (emit_dpi_oa_pack_ir / emit_dpi_oa_unpack_ir), operating on the native iW/i2W
// design slot at any width — there is no C-runtime marshal. A named-scalar 2-state
// element needs no marshal at all: its narrow `[N x iW]` storage is already the C
// array (zero-copy), and the descriptor points straight at it.

} // extern "C"
