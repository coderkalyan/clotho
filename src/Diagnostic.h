#pragma once

// Structured diagnostics: the frontend's report of what it found, as data rather
// than as pre-rendered text.
//
// Clotho used to hand back one flat `std::string` of already-formatted slang
// output plus, at most, a single "error: ..." line from the first lowering guard
// it tripped. That is fine for a CLI and useless for anything else: a language
// server needs per-item severities and ranges, a synthesis or lint mode needs to
// apply its own severity policy, and a CI report needs to key on a stable code
// rather than grep prose. So lowering emits `Diagnostic` values and rendering
// becomes a separate, optional step (`render`).
//
// This deliberately does NOT wrap slang's own Diagnostic type. Clotho's
// diagnostics come from two places -- slang's elaboration/analysis engine and
// Clotho's own lowering guards -- and downstream consumers should not have to
// care which. Both are normalized into this shape at the boundary.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ir/Ir.h"

namespace clotho {

// Resolves an ir::SourceLoc to a file position. Only needed to RENDER a
// diagnostic, never to produce or inspect one, so it stays a forward declaration.
class SourceContext;

// How bad an item is. Ordered, so `>=` works as a filter threshold.
//
// Note this is Clotho's own scale, not slang's: slang distinguishes Ignored /
// Note / Warning / Error / Fatal, and maps its Fatal onto Error here because
// Clotho has no separate "stop immediately" tier -- a lowering guard that
// cannot continue throws, and everything else accumulates.
enum class Severity : uint8_t {
    // Attached context for the item above it. Never appears at top level.
    Note,
    // The design is usable but something is suspect.
    Warning,
    // No usable module will be produced.
    Error,
};

// Where a diagnostic came from. Consumers apply different policy per origin: a
// synthesis or lint mode wants to re-rank slang's warnings without touching
// Clotho's own hard limits.
enum class DiagnosticOrigin : uint8_t {
    // slang parse / elaboration / dataflow-analysis diagnostic.
    Frontend,
    // Clotho's own checks while it lowers the design. `Diagnostic::reason` says why
    // each one stops the design.
    Lowering,
    // A finding from Clotho's own analysis rather than a limitation of it: the
    // code is legal, implemented, and simulates -- Clotho has just proved
    // something about it the author probably did not intend. Distinct from
    // Frontend because the severity policy for these differs sharply by
    // consumer: a synthesis mode wants a mismatch risk to be an error, a linter
    // a warning, and a simulation run does not care at all.
    Analysis,
    // Something outside the design: an unreadable file, a bad command line.
    Driver,
};

// Why Clotho cannot run the design. Whoever raises an error states it.
enum class ErrorReason : uint8_t {
    // The LRM forbids the code.
    Illegal,
    // Clotho cannot simulate the construct correctly.
    Unsupported,
    // Implemented, but refused unless the operator opts in (--allow-system,
    // --allow-port-coercion).
    DisabledByDefault,
    // A bug in Clotho.
    Internal,
    // Not the design's legality: an option, a file the command line names, or a
    // warning that `-Werror` makes an error.
    Invocation,
};

// The stable tag an error with this reason is reported under.
[[nodiscard]] constexpr std::string_view error_tag(ErrorReason reason) {
    switch (reason) {
        case ErrorReason::Illegal:
            return "illegal-construct";
        case ErrorReason::Unsupported:
            return "unsupported-construct";
        case ErrorReason::DisabledByDefault:
            return "disabled-by-default";
        case ErrorReason::Internal:
            return "internal-error";
        case ErrorReason::Invocation:
            return "invocation-error";
    }
    return "internal-error";
}

// The permanent number of one of Clotho's own diagnostics, E for an error and W for a
// warning, documented in docs/errors/<code>.md. Numbers are handed out in order and are
// never reused; a retired code keeps its page. Write them as E(12) and W(3):
// .github/scripts/check-docs.py finds them by that form.
struct Code {
    char     series;
    uint16_t number;

    [[nodiscard]] std::string str() const {
        std::string digits = std::to_string(number);
        return series + std::string(digits.size() < 4 ? 4 - digits.size() : 0, '0') + digits;
    }
};

[[nodiscard]] consteval Code E(uint16_t number) {
    return Code{ 'E', number };
}
[[nodiscard]] consteval Code W(uint16_t number) {
    return Code{ 'W', number };
}

// Every bug in Clotho is reported under one code.
inline constexpr Code internal_error_code = E(1);

struct Diagnostic {
    Severity         severity = Severity::Error;
    DiagnosticOrigin origin   = DiagnosticOrigin::Frontend;
    // Set on every error.
    std::optional<ErrorReason> reason;
    // Stable machine-readable identifier for filtering and suppression.
    // slang diagnostics carry their option name where they have one ("width-trunc");
    // Clotho's own carry their Code ("E0012"), and those lowering has not numbered yet
    // the tag of their reason ("unsupported-construct").
    // May be empty when the underlying diagnostic has no stable name -- consumers
    // must tolerate that rather than keying on it unconditionally.
    std::string code;
    // Human-readable text. Never contains a location prefix: the location lives
    // in `span`, and rendering adds the prefix. This is what let the old flat
    // string double as both, and it is why it could not be filtered.
    std::string message;
    // Source extent. `span.valid()` is false for an item with no location (a
    // driver-level error, or a design-wide statement).
    ir::SourceSpan span;
    // Attached context: slang's own notes, plus Clotho's "declared here" style
    // follow-ups. Each carries its own span; severity is normally Note.
    std::vector<Diagnostic> notes;
    // The producing engine's own fully-formatted rendering, when it had one.
    //
    // This exists so structuring the diagnostics does not REGRESS the CLI. slang's
    // TextDiagnosticClient emits a source snippet with a caret under the offending
    // token, which is materially better than anything worth hand-rolling here, and
    // throwing it away to gain structure would be a bad trade. So slang-origin
    // items carry their pretty text along with the structured fields, and `render`
    // prefers it. Clotho's own items get the same treatment from the same engine
    // once lowering finishes, so a refusal shows its source line and caret too;
    // an item built outside a lowering run leaves this empty and `render` formats
    // it.
    //
    // May hold terminal colour escapes, but only when the run that made it asked
    // for them (`--color-diagnostics`, or a terminal on stderr, through the
    // driver). An editor's buffer lowering never does.
    //
    // Consumers doing anything other than printing to a terminal should ignore
    // this field entirely and use the structured fields.
    std::string rendered;
    // The producing engine already showed this item to the user, in its own words.
    // The item stays in the list -- it still counts toward `has_error`, so the exit
    // status is unchanged -- but `render` skips it. Today only the driver notices
    // that follow a failure slang's Driver printed itself ("error: 'x.sv': No such
    // file or directory"), which a second line saying "command-line or
    // source-loading error" would only repeat.
    bool reported = false;
};

// Render a list in the compiler-conventional
// "file:line:col: severity: message [code]" form -- one item per line, notes
// indented beneath their parent, and `rendered` passed through verbatim where
// present. `context` may be null, in which case items render without a location.
[[nodiscard]] std::string render(const std::vector<Diagnostic>& diags, const SourceContext* context);

// True when any item would stop a module being produced.
[[nodiscard]] bool has_error(const std::vector<Diagnostic>& diags);

} // namespace clotho
