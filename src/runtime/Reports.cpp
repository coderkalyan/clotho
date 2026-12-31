// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Run-time error reports: severity tasks, bounds, null, reference and allocation checks.

#include "RuntimeInternal.h"

using namespace rt_internal;

namespace {

// Shared tail of the DPI export fatals: all are reached from inside a native C frame
// the simulator cannot unwind, so none can hand a settled state back the way
// rt_finish_coop does.
[[noreturn]] void dpi_export_fatal(std::string line) {
    std::fflush(stdout);
    line += " at ";
    append_finish_time(line, rt_diag_now());
    line += '\n';
    std::fputs(line.c_str(), stderr);
    std::fflush(stderr);
    fatal_exit();
}

[[noreturn]] void dpi_export_task_fatal(const char* name, const char* what) {
    std::string line = "FATAL: exported task '";
    line += name;
    line += "' ";
    line += what;
    dpi_export_fatal(std::move(line));
}

} // namespace

extern "C" void rt_rand_not_compiled(const char* cls) {
    std::fflush(stdout);
    std::fprintf(
      stderr, "internal error: randomize() of class %s was not compiled for the inline constraints of a call\n", cls);
    std::fflush(stderr);
    fatal_exit();
}

extern "C" void rt_dpi_export_task_suspended(const char* name) {
    // The task's coroutine came back from its first resume not done, so it parked
    // on a delay / event control / `wait`. Its caller is a C frame on the
    // simulation stack, and resuming that frame later needs the baton-pool stack
    // handoff of DPI-task phase T2 (docs/design/dpi-c.md). Until it lands, only
    // the zero-time case is supported and this one is refused loudly -- LRM
    // 35.5.1.5 blesses the suspending case, so a wrong answer here would be a
    // silent deviation, not a corner.
    dpi_export_task_fatal(name,
                          "suspended on a timing control, which needs the suspendable C "
                          "frame of DPI-task phase T2 (not implemented) [unsupported-construct]");
}

extern "C" void rt_dpi_export_task_no_task_frame(const char* name) {
    // No imported-TASK frame is live on the way in (clotho.dpi.in_import_task is
    // 0), so the innermost DPI frame is an imported FUNCTION -- or the C was not
    // reached through a DPI import at all. LRM 35.8 calls the first case never
    // legal, on the same ground SystemVerilog forbids a function performing a task
    // enable; the second has no calling thread whose time and region the task
    // could run in, so it is refused on the same line.
    dpi_export_task_fatal(name,
                          "was called from C with no imported DPI task frame live (LRM 35.8: "
                          "it is never legal to call an exported task from within an imported "
                          "function)");
}

extern "C" void rt_dpi_export_no_scope(const char* name, const char* exporters) {
    const char* const current = rt_svdpi_scope_name();
    std::string       line    = "FATAL: DPI export '";
    line += name;
    line += "' was called from C with ";
    if (current != nullptr) {
        line += "scope '";
        line += current;
        line += "'";
    } else {
        line += "no scope";
    }
    line += " current, which does not export it; it is exported from ";
    line += exporters;
    line += " (select one with svSetScope, LRM 35.5.3)";
    dpi_export_fatal(std::move(line));
}

namespace {

// ---- Deferred reports (LRM 12.4.2, 12.5.3, 16.4) ----
//
// A unique / priority violation report or a deferred immediate assertion's action is
// rendered where it executes, its arguments sampled then (LRM 16.4.1), and held until
// the region it matures in. The executing thread bumps its generation counter at each of
// its flush points (LRM 16.4.2: resuming from an event control or wait, or starting an
// activation), so an entry whose counter has moved on is dropped (LRM 12.4.2.1).
// Every entry leaves the queue at its region, so none crosses a time step.

enum class Region : uint8_t { Observed, Postponed };

// The part of a counter that flushes an entry. The low half counts resumes and activation
// starts; the high half counts `disable`s, which flush a deferred assertion's report
// (LRM 16.4.4) but not a violation report.
constexpr uint64_t kViolationFlush = UINT32_MAX;
constexpr uint64_t kAssertionFlush = UINT64_MAX;

struct Deferred {
    std::string     line; // the report, newline included; empty for a cover hit
    bool            is_cover = false;
    CoverRef        cover    = {}; // a deferred `cover`'s hit, filed instead of printed
    Region          region;
    uint64_t        flush_mask;
    const uint64_t* gen;     // the executing thread's counter; null if nothing can flush
    uint64_t        gen_val; // the counter when the entry was queued

    bool flushed() const {
        return gen != nullptr && ((*gen ^ gen_val) & flush_mask) != 0;
    }
};

std::vector<Deferred> g_deferred;

// The generation counters of fork children (a child is a thread of its own, so its resumes
// flush its own reports). Cells come from a pool because the child's frame is gone when its
// last report matures. The pool never shrinks and a cell has a stable address.
std::vector<std::unique_ptr<uint64_t>> g_gen_cells;
std::vector<uint64_t*>                 g_gen_free;

// Issue and remove the entries of one region and kind, in the order they were queued.
void mature(Region region, uint64_t flush_mask) {
    if (g_deferred.empty()) {
        return;
    }
    // Reports are simulator diagnostics, not design output, so they go to stderr. Flush
    // stdout first so buffered $display text is committed before they interleave.
    std::fflush(stdout);
    const auto due = [=](const Deferred& r) { return r.region == region && r.flush_mask == flush_mask; };
    for (const Deferred& r : g_deferred) {
        if (!due(r) || r.flushed()) {
            continue;
        }
        if (r.is_cover) {
            cover_file(r.cover, 0, nullptr);
        } else {
            std::fwrite(r.line.data(), 1, r.line.size(), stderr);
        }
    }
    std::erase_if(g_deferred, due);
    std::fflush(stderr);
}

} // namespace

extern "C" void rt_observed_case_violation(const char* banner, uint64_t now, int32_t kind, const uint64_t* gen) {
    // The message content is not LRM-mandated; the two forms name the two violations a
    // unique / priority if or case can produce.
    std::string line = banner;
    line += kind == 0 ? "no condition is true in the unique/priority if/case at time "
                      : "if/case statement is not unique (overlapping items) at time ";
    append_finish_time(line, now);
    line += '\n';
    g_deferred.push_back({ .line       = std::move(line),
                           .region     = Region::Observed,
                           .flush_mask = kViolationFlush,
                           .gen        = gen,
                           .gen_val    = gen != nullptr ? *gen : 0 });
}

extern "C" void rt_defer_report(int32_t          level,
                                uint64_t         is_final,
                                const void*      gen,
                                uint64_t         gen_val,
                                const char*      banner,
                                const rt_string* path,
                                const char*      tail,
                                const char*      fmt,
                                uint32_t         fmt_len,
                                uint32_t         argc,
                                const rt_arg*    argv) {
    io_ensure_init();
    Deferred r{ .line       = {},
                .region     = is_final != 0 ? Region::Postponed : Region::Observed,
                .flush_mask = kAssertionFlush,
                .gen        = static_cast<const uint64_t*>(gen),
                .gen_val    = gen_val };
    if (level == RT_SEVERITY_COVER) {
        r.is_cover = true;
        r.cover    = cover_ref(banner, path, tail, { fmt, fmt_len });
    } else {
        r.line = severity_line(level, banner, path, tail, { fmt, fmt_len }, argc, argv);
    }
    g_deferred.push_back(std::move(r));
}

extern "C" uint64_t* rt_gen_cell_alloc() {
    if (g_gen_free.empty()) {
        g_gen_cells.push_back(std::make_unique<uint64_t>(0));
        g_gen_free.push_back(g_gen_cells.back().get());
    }
    uint64_t* cell = g_gen_free.back();
    g_gen_free.pop_back();

    return cell;
}

// The child ended. What a flush point already discarded goes; nothing can flush the rest
// any more, so they mature in their region.
extern "C" void rt_gen_cell_free(uint64_t* cell) {
    std::erase_if(g_deferred, [cell](const Deferred& r) { return r.gen == cell && r.flushed(); });
    for (Deferred& r : g_deferred) {
        if (r.gen == cell) {
            r.gen = nullptr;
        }
    }
    *cell = 0;
    g_gen_free.push_back(cell);
}

extern "C" void rt_observed_flush() {
    // Violation reports first, then deferred assertions.
    mature(Region::Observed, kViolationFlush);
    mature(Region::Observed, kAssertionFlush);
}

extern "C" void rt_defer_flush_final() {
    mature(Region::Postponed, kAssertionFlush);
}

namespace rt_internal {

void flush_violations() {
    mature(Region::Observed, kViolationFlush);
}

void deferred_reset() {
    g_deferred.clear();
    // Cells of fork children still live at the end go back to the pool.
    g_gen_free.clear();
    for (const std::unique_ptr<uint64_t>& cell : g_gen_cells) {
        *cell = 0;
        g_gen_free.push_back(cell.get());
    }
}

std::vector<CoverSite>                           g_cover_sites;
ankerl::unordered_dense::map<std::string, size_t> g_cover_index;
ankerl::unordered_dense::map<uint64_t, uint32_t>  g_report_hits;

// The line of one severity report (LRM 20.10), newline included:
// "<LABEL>: <banner> at <time>[: <message>]". LRM 20.10 requires the report to
// carry the call's location, the hierarchical name of the scope it is made in and
// the simulation time; the first two arrive as the pieces of the banner, resolved
// when the design was lowered except for the instance's path, which the instance
// holds. They are only joined here, so a call site that does not report builds
// nothing. The time is the current one, written as the $finish banner writes
// it. The layout is not LRM-mandated (LRM 20.10).
std::string severity_line(int32_t          level,
                          const char*      banner,
                          const rt_string* path,
                          const char*      tail,
                          std::string_view fmt,
                          uint32_t         argc,
                          const rt_arg*    argv) {
    static const char* const labels[] = { "INFO", "WARNING", "ERROR", "FATAL" };
    std::string line = labels[level >= RT_SEVERITY_INFO && level <= RT_SEVERITY_FATAL ? level : RT_SEVERITY_ERROR];
    line += ": ";
    const size_t head = line.size();
    line += banner;
    if (path != nullptr) {
        line.append(str_data(path), str_len(path));
    }
    if (tail != nullptr) {
        line += tail;
    }
    if (line.size() != head) {
        line += ' ';
    }
    line += "at ";
    append_finish_time(line, rt_diag_now());
    // A bare `$error;` has no message, and a separator with nothing after it
    // reads as a truncated line.
    const size_t separator = line.size();
    line += ": ";
    render(line, fmt, argc, argv);
    if (line.size() == separator + 2) {
        line.resize(separator);
    }
    line += '\n';
    return line;
}

} // namespace rt_internal

namespace rt_internal {

CoverRef cover_ref(const char* banner, const rt_string* path, const char* tail, std::string_view fmt) {
    // "<op>\x1f<kind>\x1f<ordinal>\x1f<file:line>": the ordinal only tells two sites on a
    // line apart, and is part of the key, not of the report.
    CoverRef    ref;
    std::string parts[4];
    size_t      n = 0;
    for (const char c : fmt) {
        if (c == '\x1f' && n < 3) {
            ++n;
        } else {
            parts[n] += c;
        }
    }
    ref.op    = parts[0].empty() ? 'r' : parts[0][0];
    ref.kind  = parts[1];
    ref.where = parts[3];
    // The banner starts with "<file:line>: ", and a site outside an instance carries its
    // scope text after that; inside one the text is the path and the tail.
    const std::string_view head = banner;
    ref.name                    = std::string(head.substr(std::min(head.size(), ref.where.size() + 2)));
    if (path != nullptr) {
        ref.name.append(str_data(path), str_len(path));
    }
    if (tail != nullptr) {
        ref.name += tail;
    }
    ref.kind += '\x1f' + parts[2];
    return ref;
}

void cover_file(const CoverRef& ref, uint32_t argc, const rt_arg* argv) {
    const std::string key = ref.kind + '\x1f' + ref.where + '\x1f' + ref.name;
    auto [it, fresh]      = g_cover_index.try_emplace(key, g_cover_sites.size());
    if (fresh) {
        const size_t sep = ref.kind.find('\x1f');
        g_cover_sites.push_back(CoverSite{ .kind = ref.kind.substr(0, sep), .where = ref.where, .name = ref.name });
    }
    CoverSite& site = g_cover_sites[it->second];
    if (ref.op == 'h') {
        ++site.matches;
    } else if (argc == 1) {
        site.matches = argv[0].val[0];
    } else if (argc == 2) {
        site.has_attempts = true;
        site.attempts     = argv[0].val[0];
        site.matches      = argv[1].val[0];
    }
}

void cover_sites_write(std::FILE* f) {
    if (f != nullptr && !g_cover_sites.empty()) {
        std::fprintf(f, "\ncover statements (LRM 16.3, 16.12)\n");
        for (const CoverSite& s : g_cover_sites) {
            const char* name = s.name.empty() ? "<unnamed>" : s.name.c_str();
            if (s.has_attempts) {
                std::fprintf(f, "  %s %s  %s  attempts %" PRIu64 "  matches %" PRIu64 "\n", s.kind.c_str(), name,
                             s.where.c_str(), s.attempts, s.matches);
            } else {
                std::fprintf(f, "  %s %s  %s  hits %" PRIu64 "\n", s.kind.c_str(), name, s.where.c_str(), s.matches);
            }
        }
    }
    g_cover_sites.clear();
    g_cover_index.clear();
}

} // namespace rt_internal

extern "C" void rt_severity(int32_t          level,
                            const char*      banner,
                            const rt_string* path,
                            const char*      tail,
                            const char*      fmt,
                            uint32_t         fmt_len,
                            uint32_t         argc,
                            const rt_arg*    argv) {
    if (level == RT_SEVERITY_COVER) {
        cover_file(cover_ref(banner, path, tail, { fmt, fmt_len }), argc, argv);
        return;
    }
    // $info / $warning / $error / $fatal (LRM 20.10) or an immediate-assertion
    // default failure (LRM 16.3). A simulator diagnostic, not design output, so
    // it goes to stderr like the $finish / case-violation banners; flush stdout
    // first so buffered $display text is committed before the report interleaves.
    io_ensure_init();
    std::fflush(stdout);
    if (level == RT_SEVERITY_FATAL) {
        // LRM 20.10: $fatal "terminates the simulation with an error code". The
        // termination itself is the $finish that follows this report; the code is
        // the run's exit status.
        g_fatal_seen = true;
    }
    const std::string line = severity_line(level, banner, path, tail, { fmt, fmt_len }, argc, argv);
    std::fwrite(line.data(), 1, line.size(), stderr);
    std::fflush(stderr);
}
namespace {

// ---- Located diagnostics ----

// Reports a site makes before it goes quiet. A bad access in an always block
// re-fires on every activation, and an unbounded stream of identical lines buries
// both the first report and the design's own output.
constexpr uint32_t report_cap = 8;

// Whether a report may use colour: a terminal that is not `dumb`, with NO_COLOR
// unset (https://no-color.org). Escape codes in a redirected log or a test's
// captured stderr are corruption, not decoration. Resolved once; the answer
// cannot change while the process runs. Cached in an atomic rather than a
// function-local static, whose thread-safe initialization would need the C++ ABI
// library: two threads racing the first call compute the same answer.
std::atomic<int8_t> g_diag_color{ -1 };

bool diag_color() {
    int8_t on = g_diag_color.load(std::memory_order_relaxed);
    if (on < 0) {
#if defined(_WIN32)
        const bool tty = _isatty(_fileno(stderr)) != 0;
#else
        const bool tty = isatty(fileno(stderr)) != 0;
#endif
        const char* term = std::getenv("TERM");
        on = tty && std::getenv("NO_COLOR") == nullptr && (term == nullptr || std::strcmp(term, "dumb") != 0) ? 1 : 0;
        g_diag_color.store(on, std::memory_order_relaxed);
    }
    return on != 0;
}

// `s` when colour is on, plain otherwise. fmt emits no escape at all for a
// default-constructed style, so one call site serves both.
fmt::text_style styled(fmt::text_style s) {
    return diag_color() ? s : fmt::text_style{};
}

// The source line a marker row will be measured against. A tab is one column to
// slang, so it must occupy one column here too or the caret drifts. Rendering it
// as a single space keeps the arithmetic exact at the cost of the source's own
// indentation width.
std::string snippet_text(const char* src) {
    std::string text = src;
    std::replace(text.begin(), text.end(), '\t', ' ');
    return text;
}

// One run on a diagnostic's marker row: `width` copies of `ch` starting under
// 1-based source column `column`. A mark at column 0 (nothing to point at) is
// dropped by print_snippet.
struct SnippetMark {
    int32_t column;
    size_t  width;
    char    ch;
};

// Width of a recorded [column, end_column) source extent; 1 when the frontend
// recorded no extent, which draws a bare caret.
size_t mark_width(int32_t column, int32_t end_column) {
    return end_column > column ? static_cast<size_t>(end_column - column) : 1;
}

// The "<n> | <source>" row and, under it, the marker row carrying `marks`. The
// row is built as one padded string so two marks cannot fight over spacing;
// later marks overwrite earlier ones where they overlap. The text row puts a
// space after the bar, so source column N is offset N in the marker row.
void print_snippet(const std::string& text, int32_t line_no,
                   std::initializer_list<SnippetMark> marks, const fmt::text_style& loc,
                   const fmt::text_style& caret) {
    const std::string number = fmt::to_string(line_no);
    const std::string gutter(number.size(), ' ');
    fmt::print(stderr, loc, "{} |", number);
    fmt::print(stderr, " {}", text);
    fmt::print(stderr, "\n");
    std::string row;
    for (const SnippetMark& m : marks) {
        if (m.column <= 0 || static_cast<size_t>(m.column) > text.size() + 1) {
            continue;
        }
        const size_t at = static_cast<size_t>(m.column);
        const size_t n  = std::min(m.width, text.size() + 1 - at);
        if (row.size() < at + n) {
            row.resize(at + n, ' ');
        }
        row.replace(at, n, n, m.ch);
    }
    if (row.empty()) {
        return;
    }
    fmt::print(stderr, loc, "{} |", gutter);
    fmt::print(stderr, caret, "{}", row);
    fmt::print(stderr, "\n");
}

std::string time_text(uint64_t now) {
    std::string when;
    append_finish_time(when, now);
    return when;
}

} // namespace
namespace rt_internal {

void print_report(const Report& r) {
    io_ensure_init();
    std::fflush(stdout);

    static constexpr const char* labels[] = { "warning:", "error:", "fatal:", "internal error:" };
    const fmt::terminal_color    accent =
      r.kind == ReportKind::Warning ? fmt::terminal_color::yellow : fmt::terminal_color::red;
    const fmt::text_style label = styled(fmt::emphasis::bold | fmt::fg(accent));
    const fmt::text_style head  = styled(fmt::emphasis::bold);
    const fmt::text_style loc   = styled(fmt::fg(fmt::terminal_color::cyan));
    const fmt::text_style tag   = styled(fmt::emphasis::bold | fmt::fg(fmt::terminal_color::cyan));
    const fmt::text_style body  = styled(fmt::emphasis::faint);
    const fmt::text_style caret = styled(fmt::emphasis::bold | fmt::fg(accent));

    // Each styled run stops short of the newline: fmt closes a style after
    // everything it formatted, and a reset that lands past the line break
    // leaves the style live across it.
    fmt::print(stderr, label, "{}", labels[static_cast<size_t>(r.kind)]);
    fmt::print(stderr, head, " {}", r.headline);
    fmt::print(stderr, "\n");
    if (r.loc != nullptr) {
        fmt::print(stderr, loc, "{}", r.loc->where);
        fmt::print(stderr, "\n");
        if (r.loc->line != nullptr && r.loc->line[0] != '\0') {
            print_snippet(snippet_text(r.loc->line),
                          r.loc->line_no,
                          { SnippetMark{ r.under_column, r.under_width, '-' },
                            SnippetMark{ r.loc->column, mark_width(r.loc->column, r.loc->end_column), '^' } },
                          loc,
                          caret);
        }
    }
    for (const std::string& note : r.notes) {
        fmt::print(stderr, tag, "  note:");
        fmt::print(stderr, body, " {}", note);
        fmt::print(stderr, "\n");
    }
    std::fflush(stderr);
}

[[noreturn]] void fatal_report(const Report& r) {
    print_report(r);
    fatal_exit();
}

[[noreturn]] void fatal_exit() {
    rt_vcd_close();
    std::exit(1);
}

} // namespace rt_internal

// ---- --sanitize=bounds reports ----

extern "C" void rt_bounds_report(const rt_bounds_site* site,
                                 int64_t               index,
                                 int64_t               extent,
                                 uint32_t              flags,
                                 uint64_t              now) {
    const bool     write   = (flags & 1u) != 0;
    const bool     unknown = (flags & 2u) != 0;
    const bool     partial = (flags & 4u) != 0;
    const uint64_t key     = reinterpret_cast<uint64_t>(site) * 2 + (write ? 1 : 0);
    report_capped(key, report_cap, "further reports from this access are suppressed", [&] {
        // Laid out like a modern compiler diagnostic: what went wrong, where, the
        // offending line with a caret under the access, then the context that fits
        // in none of those. The array's name and the simulation time are notes
        // rather than headline because the snippet already shows the access.
        Report r{ .kind = ReportKind::Warning, .loc = site->index };
        // What was indexed, and how it was bounded. A runtime-sized object reports
        // the size it actually had; a declared one reports the range as written.
        // An x/z index is invalid by LRM 7.4.5 / Table 7-1 with no numeric value to
        // report, so it prints as what it is rather than as its must-plane bits.
        const char* noun = "index out of bounds";
        switch (site->what) {
            case RT_BOUNDS_BIT:
                noun = "bit select out of bounds";
                break;
            case RT_BOUNDS_PART:
                noun = partial ? "part select partly out of bounds" : "part select out of bounds";
                break;
            case RT_BOUNDS_CHAR:
                noun = "string index out of bounds";
                break;
            case RT_BOUNDS_QUEUE_OP:
                noun = "queue index out of bounds";
                break;
            case RT_BOUNDS_EMPTY_POP:
                noun = "pop from an empty queue";
                break;
            case RT_BOUNDS_ASSOC_KEY:
                noun = "associative array key is invalid (x or z)";
                break;
            default:
                break;
        }
        if (site->what == RT_BOUNDS_EMPTY_POP || site->what == RT_BOUNDS_ASSOC_KEY) {
            // No index and no bound to name: x/z makes ANY key invalid, not just
            // one outside some range (LRM 7.8.4 / 7.8.5), so the headline is the
            // whole finding, same as an empty-queue pop.
            r.headline = noun;
        } else {
            const std::string idx  = unknown ? std::string("x") : fmt::to_string(index);
            const std::string subj = site->what == RT_BOUNDS_PART ? fmt::format("index {} +: {}", idx, site->width)
                                                                  : fmt::format("index {}", idx);
            const char*       unit = site->what == RT_BOUNDS_CHAR                                    ? "length"
                                     : (site->what == RT_BOUNDS_BIT || site->what == RT_BOUNDS_PART) ? "width"
                                                                                                     : "size";
            const std::string bound =
              extent >= 0 ? fmt::format("{} {}", unit, extent) : fmt::format("range [{}:{}]", site->left, site->right);
            r.headline = fmt::format("{}: {}, {}", noun, subj, bound);
        }
        // The marker row: `^^^` under the index expression, `---` under the
        // array it indexes when both landed on this line.
        const rt_loc& acc = *site->access;
        if (acc.line_no == site->index->line_no) {
            size_t n = mark_width(acc.column, acc.end_column);
            if (n == 1) {
                // No extent recorded for the indexed expression. Fall back to
                // its name, and only where the source really spells it at that
                // column -- a hierarchical `name` is not what the statement
                // wrote, and the leaf may be renamed by a `` `define ``.
                const char*            dot  = std::strrchr(site->name, '.');
                const std::string_view leaf = dot != nullptr ? dot + 1 : site->name;
                const std::string_view text = site->index->line;
                const size_t           at   = static_cast<size_t>(acc.column) - 1;
                if (acc.column > 0 && at + leaf.size() <= text.size() && text.compare(at, leaf.size(), leaf) == 0) {
                    n = leaf.size();
                }
            }
            r.under_column = acc.column;
            r.under_width  = n;
        }
        r.notes.push_back(fmt::format("{} '{}' at {}", write ? "write to" : "read of", site->name, time_text(now)));
        return r;
    });
}

extern "C" void rt_query_dim_report(const rt_loc* site, uint64_t now) {
    report_capped(
      reinterpret_cast<uint64_t>(site) * 2, report_cap, "further reports from this query are suppressed", [&] {
          return Report{ .kind     = ReportKind::Warning,
                         .headline = "array query on an associative dimension without an integral index",
                         .loc      = site,
                         .notes    = { fmt::format("the result is x (LRM 20.7), at {}", time_text(now)) } };
      });
}

// ---- --sanitize=divzero reports ----

extern "C" void rt_divzero_report(const rt_loc* site, uint64_t now) {
    report_capped(
      reinterpret_cast<uint64_t>(site) * 2, report_cap, "further reports from this operation are suppressed", [&] {
          return Report{ .kind     = ReportKind::Warning,
                         .headline = "division by zero in a 2-state operation",
                         .loc      = site,
                         .notes    = { fmt::format("the result is 0, the x of LRM 11.4.3 made 0 by a "
                                                   "2-state result (LRM 6.3.1), at {}",
                                                   time_text(now)) } };
      });
}

// ---- Bounded queue overflow (LRM 7.10.5) ----

extern "C" void rt_queue_overflow_report(const rt_alloc_site* site, uint64_t bound, uint64_t wanted,
                                         uint64_t now) {
    // One report per overflowing operation, none suppressed: LRM 7.10.5 has every
    // overflow announced, so a loop that overflows a queue prints a line per pass.
    const uint64_t    limit   = bound + 1;
    const std::string subject = site->name != nullptr && site->name[0] != '\0'
                                  ? fmt::format("bounded queue '{}'", site->name)
                                  : std::string("bounded queue");
    print_report(
      { .kind     = ReportKind::Warning,
        .headline = fmt::format(
          "{} overflows: {} elements do not fit, it holds at most {} ([$:{}])", subject, wanted, limit, bound),
        .loc   = site->loc,
        .notes = { fmt::format(
          "the first {} elements are kept and the last {} dropped, at {}", limit, wanted - limit, time_text(now)) } });
}

// ---- $fread start address outside the memory (docs/LRM_NOTES.md 55) ----

extern "C" void rt_fread_range_report(const rt_loc* site,
                                      int64_t       start,
                                      int64_t       decl_left,
                                      int64_t       decl_right,
                                      uint64_t      now) {
    report_capped(
      reinterpret_cast<uint64_t>(site) * 2, report_cap, "further reports from this call are suppressed", [&] {
          return Report{ .kind     = ReportKind::Warning,
                         .headline = fmt::format("$fread start address {} is outside the memory range "
                                                 "[{}:{}]",
                                                 start,
                                                 decl_left,
                                                 decl_right),
                         .loc      = site,
                         .notes    = { fmt::format("nothing was read and the result is 0, at {}", time_text(now)) } };
      });
}

// ---- $readmemh / $readmemb diagnostics (LRM 21.4) ----

void rt_internal::mem_load_report(const rt_loc*      site,
                                  bool               error,
                                  const std::string& headline,
                                  const std::string& note) {
    const auto make = [&] {
        return Report{ .kind     = error ? ReportKind::Error : ReportKind::Warning,
                       .headline = headline,
                       .loc      = site,
                       .notes    = { fmt::format("{}, at {}", note, time_text(rt_diag_now())) } };
    };
    // An error ends its load, which the design has to be told (LRM 21.4): only warnings
    // are limited per call.
    if (site == nullptr || error) {
        print_report(make());
        return;
    }
    report_capped(
      reinterpret_cast<uint64_t>(site) * 2, report_cap, "further warnings from this call are suppressed", make);
}

// ---- A thread that may not schedule an event (LRM 13.4.4) ----

extern "C" const rt_caller* rt_caller_swap(rt_wheel* wheel, const rt_caller* caller) {
    return std::exchange(rt_internal::state_of(wheel)->caller, caller);
}

extern "C" void rt_schedule_check(rt_wheel* wheel, const rt_loc* site, uint32_t is_fork) {
    const rt_caller* const caller = rt_internal::state_of(wheel)->caller;
    if (caller == nullptr || (caller->forks_only != 0 && is_fork == 0)) {
        return;
    }
    fatal_report({ .kind     = ReportKind::Fatal,
                   .headline = fmt::format("a statement that schedules an event was reached in a function called "
                                           "from {}",
                                           caller->name),
                   .loc      = site,
                   .notes    = { fmt::format("at {}; only a thread of an initial or always procedure may call a "
                                             "function that schedules an event (LRM 13.4.4)",
                                             time_text(rt_wheel_now(wheel))) } });
}

// ---- Interface classes (LRM 8.26) ----

extern "C" int32_t rt_implements(const rt_iface_entry* entries, const void* type) {
    for (; entries->type != nullptr; ++entries) {
        if (entries->type == type) {
            return 1;
        }
    }
    return 0;
}

extern "C" const void* const* rt_iface_methods(const rt_iface_entry* entries, const void* table) {
    // A handle refers to an object whose class implements the interface (LRM 8.26.5).
    for (; entries->type != nullptr; ++entries) {
        if (entries->table == table) {
            return entries->methods;
        }
    }
    std::fflush(stdout);
    std::fputs("internal error: the class of an object does not implement the interface of its handle\n", stderr);
    std::fflush(stderr);
    fatal_exit();
}

// ---- Null class-handle dereference (LRM 8.4) ----

extern "C" void rt_null_handle(const rt_null_site* site, uint64_t now) {
    // Reached only from the guard the backend plants ahead of every class-handle
    // dereference and every virtual dispatch. LRM 8.4 leaves the result of an
    // access through a null handle indeterminate and permits an implementation
    // error; the untrapped alternative is an inttoptr to address zero and a
    // segfault carrying nothing that points back at the design.
    const bool        iface = site->kind == RT_NULL_IFACE;
    const bool        cover = site->kind == RT_NULL_COVERGROUP;
    const std::string when  = time_text(now);
    fatal_report(
      { .kind     = ReportKind::Fatal,
        .headline = iface   ? "use of a null virtual interface"
                    : cover ? "use of a null covergroup handle"
                            : "dereference of a null class handle",
        .loc      = site->loc,
        .notes    = { iface   ? fmt::format("the handle names no interface instance at {} -- it was never assigned "
                                            "one, or was assigned null",
                                            when)
                      : cover ? fmt::format("the handle holds no covergroup at {} -- it was never constructed, was "
                                            "assigned null, or belongs to a shallow copy (LRM 8.12)",
                                            when)
                              : fmt::format("the handle holds no object at {} -- it was never assigned one, or was "
                                            "assigned null",
                                            when),
                      iface   ? "assign an elaborated interface instance to the handle before reaching a member "
                                "through it (LRM 25.9)"
                      : cover ? "construct the covergroup with `new` before using it (LRM 19.4)"
                              : "construct the object with `new` before reaching a member through it (LRM 8.4)" } });
}

// ---- A 4-state value that breaks the encoding's invariants ----

extern "C" void rt_encoding_violation(const rt_loc* site, uint64_t now) {
    // Reached only from the check the backend plants under CLOTHO_EXTRA_ASSERTS.
    // It is Clotho's own bug, not the design's:
    // some operation produced a value with must & ~may != 0 or a z bit that is not
    // an unknown bit. Fatal, like rt_null_handle, because the value is already
    // stored or passed and nothing downstream can be trusted.
    fatal_report({ .kind     = ReportKind::Internal,
                   .headline = "a 4-state value violates the encoding invariants",
                   .loc      = site,
                   .notes    = { fmt::format("at {}, must & ~may != 0 or z & ~(may & ~must) != 0; this is a bug in "
                                             "Clotho, not in your design",
                                             time_text(now)) } });
}

// ---- A value the x/z analysis proved free of a plane holds one ----

extern "C" void rt_xz_audit_violation(const rt_loc* site, const char* inst, uint32_t planes, uint64_t now) {
    // Reached only from the x/z audit (SimulationConfig::xz_audit). Fatal like
    // rt_encoding_violation: the claim that failed is what storage was laid out by.
    const bool x = (planes & 1u) != 0;
    const bool z = (planes & 2u) != 0;
    fatal_report({ .kind     = ReportKind::Internal,
                   .headline = fmt::format("a value the x/z analysis proved free of {} holds {}",
                                           x && z ? "x and z"
                                           : x    ? "x"
                                                  : "z",
                                           x && z ? "both"
                                           : x    ? "x"
                                                  : "z"),
                   .loc      = site,
                   .notes    = { fmt::format("at {}, computed by `{}`; the may-x / may-z analysis "
                                             "(src/ir/Analysis.cpp) is unsound here; this is a bug in Clotho, not "
                                             "in your design",
                                             time_text(now),
                                             inst) } });
}

// The design's epoch-to-name table, registered once before it runs.
const rt_container_name* g_ref_names       = nullptr;
uint64_t                 g_ref_names_count = 0;

extern "C" void rt_ref_names(const rt_container_name* table, uint64_t count) {
    g_ref_names       = table;
    g_ref_names_count = count;
}

// The container whose relocation epoch lives at `epoch`, by its quoted declared
// name, or described when it has no statically known address -- a container
// inside a class body or inside another container's buffer. Naming nothing beats
// naming the wrong one: for `outer[0][0]` the epoch is the INNER queue's, so
// reporting the outer container's name would point at a place that did not move.
//
// Linear: reached at most once per run, from a report that is about to print.
std::string ref_container(const void* epoch) {
    for (uint64_t i = 0; i < g_ref_names_count; ++i) {
        if (g_ref_names[i].epoch == epoch) {
            return fmt::format("'{}'", g_ref_names[i].name);
        }
    }
    return "its container";
}

extern "C" void rt_ref_stale(const rt_ref_site* site, const void* epoch, uint64_t expect,
                             uint64_t actual, uint64_t now) {
    // Reached only from the guard the backend plants ahead of every dereference
    // through a `ref` formal, and only in the `actual > expect` direction -- the
    // guard routes the impossible one to rt_ref_epoch_regress instead. The
    // container was restructured while the ref was live, so the interior pointer
    // no longer names the actual and LRM 13.5.2's "the formal refers to the
    // actual" has stopped holding. --loose-stale-ref downgrades this one to a
    // once-per-site warning.
    const auto report = [&](ReportKind kind, const std::string& what) {
        return Report{ .kind     = kind,
                       .headline = fmt::format("ref '{}' is stale: {} was restructured (epoch {}, ref formed at "
                                               "epoch {})",
                                               site->formal,
                                               what,
                                               actual,
                                               expect),
                       .loc      = site->loc,
                       .notes    = { fmt::format("a push, insert, delete, resize, reorder or whole-value assignment "
                                                 "to {} by {} moved the element '{}' was bound to",
                                                 what,
                                                 time_text(now),
                                                 site->formal) } };
    };
    if (g_ref_stale_warn != 0) {
        report_capped(reinterpret_cast<uint64_t>(site) * 2,
                      1,
                      "--loose-stale-ref: proceeding through the stale pointer anyway, and further reports from "
                      "this dereference are suppressed",
                      [&] { return report(ReportKind::Warning, ref_container(epoch)); });
        return;
    }
    const std::string what = ref_container(epoch);
    Report            r    = report(ReportKind::Fatal, what);
    r.notes.push_back(fmt::format(
      "do not restructure {} while the ref is live, or pass the element by value instead (LRM 13.5.2)", what));
    fatal_report(r);
}

extern "C" void rt_ref_epoch_regress(const rt_ref_site* site, const void* epoch,
                                     uint64_t expect, uint64_t actual, uint64_t now) {
    // The guard reached this because the container's epoch is BELOW the one the
    // ref recorded. Every bump is a ++ and no path resets the field, so a
    // container's epoch can only ever climb: no design can produce this. It means
    // the epoch plumbing itself is wrong -- a missing bump, a handle whose epoch
    // was copied rather than advanced, or a wrong value captured when the ref was
    // formed. --loose-stale-ref deliberately does not apply, because the invariant
    // being violated is Clotho's and not the design's.
    const std::string what = ref_container(epoch);
    fatal_report(
      { .kind     = ReportKind::Fatal,
        .headline = fmt::format("internal error: the relocation epoch of {} ran backwards", what),
        .loc      = site->loc,
        .notes    = { fmt::format("{} is at epoch {} but ref '{}' was formed at epoch {}, at {}",
                                  what,
                                  actual,
                                  site->formal,
                                  expect,
                                  time_text(now)),
                      "this is a bug in Clotho's epoch plumbing, not an error in the design -- please report it "
                      "with the source line above (docs/design/data-model.md)" } });
}

namespace {

// The outermost level of the chain that has moved, or null. Outermost first: level n's epoch
// lives in level n-1's buffer, so it may be read only once level n-1 is proven current.
const rt_ref_witness* first_moved(const rt_ref_site* site, const rt_ref_witness* chain, const void* wheel) {
    for (; chain->epoch != nullptr; ++chain) {
        const uint64_t actual = *chain->epoch;
        if (actual == chain->expect) {
            continue;
        }
        // Epochs only ever advance, so a current value BELOW the expected one means
        // the epoch plumbing itself is wrong, not the design.
        if (actual < chain->expect) {
            rt_ref_epoch_regress(
              site, chain->epoch, chain->expect, actual, rt_wheel_now(static_cast<const rt_wheel*>(wheel)));
        }
        return chain;
    }
    return nullptr;
}

} // namespace

extern "C" void rt_ref_check(const rt_ref_site* site, const rt_ref_witness* chain, const void* wheel) {
    // The first level that moved is reported and ends the walk -- in warn mode rt_ref_stale
    // returns, and the deeper witnesses live in storage the reported restructuring may have
    // released.
    if (const rt_ref_witness* at = first_moved(site, chain, wheel)) {
        rt_ref_stale(site, at->epoch, at->expect, *at->epoch, rt_wheel_now(static_cast<const rt_wheel*>(wheel)));
    }
}

extern "C" int rt_ref_moved(const rt_ref_site* site, const rt_ref_witness* chain, const void* wheel) {
    return first_moved(site, chain, wheel) != nullptr ? 1 : 0;
}

extern "C" void rt_tagged_access(const rt_tagged_site* site, uint64_t tag, uint32_t tag_unknown,
                                 uint64_t now) {
    // Reached only from the guard the backend plants ahead of every tagged-union
    // member read and member assignment. LRM 11.9 makes such an access "completely
    // type-checked" and says an inconsistent one "results in a run-time error";
    // the untrapped alternative is reinterpreting one member's bits as another's,
    // exactly what LRM 7.3.2 says a tagged union exists to prevent.

    // The tag names itself only when it is defined and in range; an x/z tag (an
    // uninitialized tagged union, LRM 11.9) or a value past the member table
    // names no member at all.
    std::string held;
    if (tag_unknown != 0) {
        held = "undefined (x)";
    } else if (tag < site->count) {
        held = fmt::format("`{}`", std::string_view(site->names[tag], site->name_lens[tag]));
    } else {
        held = fmt::format("no member (tag {})", tag);
    }

    const char* const verb = site->is_write != 0 ? "assignment to" : "read of";
    fatal_report({ .kind     = ReportKind::Fatal,
                   .headline = fmt::format(
                     "{} tagged-union member `{}`, which the current tag does not select", verb, site->member),
                   .loc   = site->loc,
                   .notes = { fmt::format("the tag selects {} at {}", held, time_text(now)),
                              fmt::format("a tagged union's tag and value change only together, through a whole-value "
                                          "`tagged` expression -- assign `tagged {} (...)` before reaching this member "
                                          "(LRM 11.9)",
                                          site->member) } });
}
namespace {

// The noun a headline names the failing object by. Callers say "this <noun>"
// rather than "a <noun>": one phrasing serves "queue" and "associative array"
// alike, and it pairs with the caret already pointing at the statement.
const char* site_noun(const rt_alloc_site* site) {
    return site != nullptr && site->what != nullptr ? site->what : "value";
}

} // namespace
namespace rt_internal {

// Shared body of every heap-failure fatal. The caller composes the whole
// headline, so each failure leads with what is wrong with the size rather than
// with the machinery that noticed.
[[noreturn]] void alloc_fatal(const rt_alloc_site* site, uint64_t now, const std::string& headline) {
    static constexpr rt_loc unknown{ "<unknown>", "", 0, 0, 0 };
    fatal_report({ .kind     = ReportKind::Fatal,
                   .headline = headline,
                   .loc      = site != nullptr ? site->loc : &unknown,
                   .notes    = { fmt::format("at {}", time_text(now)) } });
}

} // namespace rt_internal
namespace {

// Render a byte count the way a person reads one: exact, plus a rounded binary
// magnitude once it stops being legible on its own.
std::string bytes_text(uint64_t n) {
    static const char* const unit[] = { "bytes", "KiB", "MiB", "GiB", "TiB", "PiB", "EiB" };
    if (n < 1024) {
        return fmt::format("{} bytes", n);
    }
    double      v = static_cast<double>(n);
    std::size_t u = 0;
    while (v >= 1024.0 && u + 1 < sizeof(unit) / sizeof(unit[0])) {
        v /= 1024.0;
        ++u;
    }
    return fmt::format("{} bytes ({:.1f} {})", n, v, unit[u]);
}

} // namespace
namespace rt_internal {

// Declared with the format renderer, defined here because it reports in exactly
// the shape alloc_fatal already builds: a headline, the statement's location and
// source caret, and the simulation time. Nothing about that block is specific to
// allocation -- only its callers were, until LRM §21.3.3's runtime format string
// gave the renderer design errors of its own to report.
[[noreturn]] void dynfmt_fatal(const rt_fmt_dyn* dyn, const std::string& what) {
    alloc_fatal(dyn != nullptr ? dyn->site : nullptr, rt_diag_now(), what);
}

void dynfmt_warn(const rt_fmt_dyn* dyn, const std::string& what) {
    static constexpr rt_loc unknown{ "<unknown>", "", 0, 0, 0 };
    const rt_alloc_site*    site = dyn != nullptr ? dyn->site : nullptr;
    print_report({ .kind     = ReportKind::Warning,
                   .headline = what,
                   .loc      = site != nullptr ? site->loc : &unknown,
                   .notes    = { fmt::format("at {}", time_text(rt_diag_now())) } });
}

} // namespace rt_internal

extern "C" uint64_t rt_diag_now(void) {
    return g_diag_wheel != nullptr ? rt_wheel_now(g_diag_wheel) : 0;
}
namespace {

// The body behind both public entry points. `zeroed` picks calloc, whose large
// requests come back as untouched zero pages; the diagnostics are identical
// because the failure modes are.
void* alloc_bytes(uint64_t size, const rt_alloc_site* site, uint64_t now, bool zeroed) {
    if (size == 0) {
        // Every caller treats a null buffer with a zero length as the empty
        // container, and malloc(0) may hand back a pointer that must still be
        // freed. Normalizing here keeps the "null means empty" invariant.
        return nullptr;
    }
    // size_t is the only ceiling: a 32-bit host cannot address a >4 GiB buffer
    // however much the design asks for, and saying so beats a truncating cast.
    if (size > static_cast<uint64_t>(SIZE_MAX)) {
        alloc_fatal(site, now,
                    fmt::format("size for this {} exceeds what this machine can address: {}",
                                site_noun(site), bytes_text(size)));
    }
    const size_t bytes = static_cast<size_t>(size);
    void*        p     = zeroed ? std::calloc(bytes, 1) : std::malloc(bytes);
    if (p == nullptr) {
        alloc_fatal(site, now,
                    fmt::format("out of memory for this {}: the system refused {}",
                                site_noun(site), bytes_text(size)));
    }
    // The one place every string and container buffer is born (GcBuffers.h).
    buffer_charge(size);
    return p;
}

} // namespace

extern "C" void* rt_alloc_checked(uint64_t size, const rt_alloc_site* site, uint64_t now) {
    return alloc_bytes(size, site, now, /*zeroed=*/false);
}

extern "C" uint64_t rt_alloc_elems_size(uint64_t count, uint64_t stride, const rt_alloc_site* site,
                                        uint64_t now) {
    uint64_t size = 0;
    if (__builtin_mul_overflow(count, stride, &size)) {
        alloc_fatal(site, now,
                    fmt::format("size for this {} overflows: {} elements of {} bytes exceeds the "
                                "largest object this machine can address",
                                site_noun(site), count, stride));
    }
    return size;
}

extern "C" void* rt_alloc_elems_checked(uint64_t count, uint64_t stride, const rt_alloc_site* site,
                                        uint64_t now) {
    return rt_alloc_checked(rt_alloc_elems_size(count, stride, site, now), site, now);
}

extern "C" void* rt_zalloc_elems_checked(uint64_t count, uint64_t stride,
                                         const rt_alloc_site* site, uint64_t now) {
    return alloc_bytes(rt_alloc_elems_size(count, stride, site, now), site, now,
                       /*zeroed=*/true);
}

extern "C" void rt_alloc_negative(int64_t n, const rt_alloc_site* site, uint64_t now) {
    alloc_fatal(site, now,
                fmt::format("invalid negative size for this {}: {}", site_noun(site), n));
}

// A runtime replication multiplier with an illegal value (see Runtime.h). Two
// headlines, one shape: the negative one names the value the design computed,
// the x/z one cannot (an unknown has no value to print).
extern "C" void rt_string_repl_invalid(int64_t count, uint32_t unknown, const rt_alloc_site* site,
                                       uint64_t now) {
    if (unknown != 0) {
        alloc_fatal(site, now,
                    fmt::format("invalid x/z multiplier for this {} (LRM 11.4.12.1 requires a "
                                "non-x, non-z multiplier)",
                                site_noun(site)));
    }
    alloc_fatal(site, now,
                fmt::format("invalid negative multiplier for this {}: {} (LRM 11.4.12.1 requires "
                            "a non-negative multiplier)",
                            site_noun(site), count));
}
