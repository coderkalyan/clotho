#pragma once

// Source locations as the IR carries them. Separate from Ir.h so that an interface which only
// reports locations does not make its users depend on the IR.

#include <cstdint>
#include <functional>
#include <string>

namespace clotho::ir {

// Opaque, frontend-defined per-instruction source location (no reserved values).
// A point, not an extent: the instruction column is one of the hottest arrays in
// the compiler, so it stays 8 bytes per instruction. Constructs a report or an
// editor points AT carry a SourceSpan instead (see below).
enum class SourceLoc : uint64_t {};

// Source extent of one construct: [start, end], both inclusive-of-the-token-start
// in the frontend's encoding. `end == start` means only a point is known — a
// compiler-synthesized construct, or a diagnostic reported at a bare location.
//
// Deliberately NOT stored per instruction. It is attached to the construct-level
// entities that span-based tooling actually addresses (a process, a function, a
// diagnostic), where the count is thousands rather than millions and 16 bytes is
// free. Signals get a bare SourceLoc instead: there can be a million of them and
// "go to declaration" only needs a point.
struct SourceSpan {
    SourceLoc start{ 0 };
    SourceLoc end{ 0 };

    // True when the span carries any location at all. SourceLoc{0} is the
    // frontend's "no location" value (buffer id 0 is slang's invalid buffer).
    [[nodiscard]] bool valid() const {
        return start != SourceLoc{ 0 };
    }

    bool operator==(const SourceSpan&) const = default;
};

// What a resolver can say about a source construct: enough to print a location,
// and enough to draw the snippet-and-underline block under it.
struct SourceText {
    // "<file>:<line>:<col>", or "<unknown>" when the location cannot be
    // resolved.
    std::string where;
    // The source line the construct starts on, verbatim and without its
    // newline. Empty when unavailable, which callers must tolerate.
    std::string line;
    // 1-based line and column of the construct's first character; 0 when
    // unknown.
    uint32_t line_no = 0;
    uint32_t column  = 0;
    // 1-based column one past the construct's last character, so the underline
    // spans [column, end_column). Equals `column` when no extent was recorded
    // or the construct runs onto another line — draw a single caret then.
    uint32_t end_column = 0;
};

// Optional hook turning a source extent into the above. The span's `end` is
// SourceLoc{0} for a construct recorded as a bare point.
//
// The IR core cannot decode a SourceLoc itself: the (buffer, offset) mapping
// lives in the slang-aware frontend, and keeping this library free of slang is
// the point of the clotho_ir_core / clotho split. So a caller that wants
// located output passes a resolver (in practice one built over
// `SourceContext`). Default-constructed means "no locations available", which
// is what tests want -- golden IR text must not depend on file paths.
using LocResolver = std::function<SourceText(SourceSpan)>;

} // namespace clotho::ir
