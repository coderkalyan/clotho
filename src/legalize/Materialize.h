#pragma once

// Materialize: render a legalized design back as SystemVerilog with the
// implicit parts written out.
//
// A process's statements are written in program order. Where the `else` of an
// `if` leaves a signal holding that the other arm assigns, what belongs there
// follows from the classification:
//
//   Comb       nothing: the signal is assigned on every path.
//   Latch      a comment. `q = q` in a level-sensitive block would be a
//              combinational loop.
//   Flop       `q <= q`, a clock enable, where that changes nothing: the path
//              has not assigned q and no other process writes it. A comment
//              otherwise.
//
// The round-trip test in tests/legalize_test.cpp is the acceptance: the rendered
// source must re-lower to the SAME classification.
//
// A separate header and translation unit from Legalize.h because this is a
// consumer of the result, the way Printer is a consumer of Ir -- nothing in the
// analysis depends on it.

#include <cstdint>
#include <string>
#include <vector>

#include "Legalize.h"
#include "SynthConfig.h"
#include "ir/Module.h"

namespace clotho::legalize {

// The names the writer actually emitted, indexed by handle.
//
// Produced by the same call the writer uses, which is the only way the sidecar's
// `original -> emitted` map can be true rather than a second guess at it.
struct EmittedNames {
    std::vector<std::string> sig;   // by ir::Signal
    std::vector<std::string> fn;    // by ir::FunctionId
    std::vector<std::string> mod;   // by scope id; empty when Hierarchy::Flat
    std::vector<std::string> scope; // by scope id: the full instance path
};

// Something of the design that the written SystemVerilog leaves out. Wording it is
// the caller's.
struct Omission {
    enum class Kind : uint8_t {
        // A process legalization rejected; `finding` says why.
        RejectedProcess,
        // A process holding something with no written form.
        Process,
        // The assignments one process makes to `symbol`.
        Assignment,
        // The declaration of `symbol`, whose type `detail` names.
        Declaration,
        // The connection of port `symbol`.
        Connection,
        // The declaration of the called function or task `symbol`.
        Subroutine,
        // A process of no module instance, which assigns `symbol`.
        OutsideInstance,
    };

    Kind           kind{};
    ir::SourceSpan span{};
    // The leaf of the name the design's source gives what is left out, or empty
    // for something the source does not name.
    std::string symbol;
    Finding     finding{};
    const char* detail = "";
};

// Render `module` as SystemVerilog.
//
// `result` is OPTIONAL. Given one, a process legalization rejected is left out
// and the implicit arms of the others are written as above. Given nullptr, this
// is a 1:1 structural translation: nothing is inferred.
//
// Whatever of the design the output cannot say -- a process the analysis
// rejected, an expression this renderer does not cover, a subroutine, a
// declaration or a connection with no written form -- is left out, marked by a
// comment where there is a place for one, and appended to `omissions`, once for
// each construct of the source however many instances it has.
// The JSON sidecar: everything the emitted SystemVerilog cannot carry.
//
// Two things downstream needs and the text cannot hold. The NAME MAP, because
// normalization renames and every SDC constraint, physical script and area report
// keys on the original hierarchical path -- an emitter that renames without a map
// is unusable in a real flow (7.3). And the CLASSIFICATION, because "this signal is
// a flop on posedge clk with an async reset" is the analysis's product, not a
// property of the source text.
//
// `result` may be null; the classification section is then omitted rather than
// guessed. Names come from the same computation the writer uses, so the map is true
// by construction rather than by agreement.
[[nodiscard]] std::string sidecar(const ir::Module& module, const Result* result = nullptr, SynthConfig cfg = {});

[[nodiscard]] std::string materialize(const ir::Module&      module,
                                      const Result*          result    = nullptr,
                                      SynthConfig            cfg       = {},
                                      std::vector<Omission>* omissions = nullptr);

} // namespace clotho::legalize
