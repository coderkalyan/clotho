#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Lower.h"

using namespace clotho;

namespace {

std::string lower_error(std::string_view source) {
    const LowerResult r = lower_text(source);
    return r.ok ? std::string{} : r.diagnostic_text();
}

} // namespace

// Guard: a net delay forces the net onto the per-driver-slot/resolver path,
// which only folds a flat packed plane -- an unpacked-aggregate net has no
// such fold (WireRes is packed-only), so it is refused rather than silently
// mishandled.
TEST_CASE("net delay: an unpacked-aggregate net is rejected") {
    const std::string err = lower_error(R"(
        module m;
            logic a, b;
            wire struct {logic x; logic y;} #5 w;
            assign w = '{a,b};
        endmodule)");
    CHECK(err.find("unpacked-aggregate") != std::string::npos);
}

// The same for a plain unpacked ARRAY of nets, driven or not: a driverless
// `tri1 [3:0] #5 t [0:1]` took the delayed resolver store, which wrote element 0
// only, so t[1] read x where LRM 6.6.5 gives the pull (1111). A driven one already
// failed at its driver; the declaration is what is refused now.
TEST_CASE("net delay: an unpacked array of nets is rejected") {
    for (const std::string_view decl :
         { "tri1 [3:0] #5 t [0:1];", "wire [3:0] #3 w [0:1];", "wire [3:0] #3 w [0:1][0:1];", "wand #2 w [0:2];" }) {
        const std::string err = lower_error("module m;\n " + std::string(decl) + "\nendmodule");
        CHECK_MESSAGE(err.find("unpacked-array or unpacked-aggregate net") != std::string::npos, err, " for ", decl);
    }
}
