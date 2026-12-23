// How diagnostics are rendered: the source snippet under a Clotho refusal, the
// colour of the text, and the driver notices that would only repeat what slang's
// Driver already printed.
//
// These are library-level checks of `Diagnostic::rendered` and `diagnostic_text`.
// The command line's own behaviour (what reaches stderr, the exit status) is
// pinned as a process in cli_test.cpp.

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "Diagnostic.h"
#include "Lower.h"
#include "Refusal.h"

using namespace clotho;

namespace {

namespace fs = std::filesystem;

// A nonblocking assignment to a class property: legal SystemVerilog Clotho refuses
// with a located `unsupported-construct` error. Line 5, column 5 is the refusal.
constexpr std::string_view kRefused = R"(module top;
  class C; int v; endclass
  C c = new;
  initial begin
    c.v <= 1;
    #1 $display(c.v);
  end
endmodule
)";

constexpr std::string_view kEsc = "\x1b[";

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

// A directory of design files, removed with the test.
struct Files {
    fs::path dir;

    Files() : dir(fs::temp_directory_path() / ("clotho_diag_render_" + std::to_string(counter()++))) {
        fs::create_directories(dir);
    }
    ~Files() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
    Files(const Files&)            = delete;
    Files& operator=(const Files&) = delete;

    std::string write(std::string_view name, std::string_view text) const {
        const fs::path p = dir / name;
        std::ofstream(p, std::ios::binary) << text;
        return p.string();
    }

    static int& counter() {
        static int n = 0;
        return n;
    }
};

LowerResult lower_args(const std::vector<std::string>& args) {
    const std::vector<std::string_view> views(args.begin(), args.end());
    return lower_sources(views);
}

} // namespace

TEST_CASE("a Clotho refusal carries its source line and a caret") {
    const LowerResult r = lower_text(kRefused);
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.diagnostics.size() == 1);
    const Diagnostic& d = r.diagnostics[0];
    CHECK(d.reason == ErrorReason::Unsupported);
    CHECK(contains(d.rendered, ":5:5: error: "));
    CHECK(contains(d.rendered, "[unsupported-construct]"));
    CHECK(contains(d.rendered, "\n    c.v <= 1;\n    ^"));
    CHECK(d.rendered == r.diagnostic_text());
}

TEST_CASE("slang's errors are illegal code") {
    // LRM Table 11-1: `%` takes integral operands.
    const LowerResult r = lower_text("module m; real r; initial r = r % 2.0; endmodule");
    clotho::test::check_error(r, ErrorReason::Illegal, "binary expression");
    REQUIRE_FALSE(r.diagnostics.empty());
    CHECK(r.diagnostics.back().origin == DiagnosticOrigin::Frontend);
}

// `-Werror` changes nothing about an error that would be one without it.
TEST_CASE("an error keeps its reason under -Werror") {
    const Files files;
    const auto  check = [&](std::string_view name, std::string_view text, ErrorReason reason, std::string_view needle) {
        const std::string      path   = files.write(name, text);
        const std::string_view args[] = { "-Werror", path };
        clotho::test::check_error(lower_sources(args), reason, needle);
    };
    // LRM 23.10.1: the last defparam wins, which slang does not do.
    check("defparam.sv",
          "module c #(parameter P = 1); endmodule\n"
          "module m; c i(); defparam i.P = 2; defparam i.P = 3; endmodule\n",
          ErrorReason::Unsupported,
          "defparam override");
    // LRM 5.7.1: a number does not start with an underscore.
    check("underscore.sv",
          "module m; reg [3:0] n; initial n = 4'b_1; endmodule\n",
          ErrorReason::Illegal,
          "leading underscore");
}

TEST_CASE("an error the command line causes is not the design's") {
    const Files       files;
    const std::string path = files.write("unused.sv", "module m; int unused; endmodule\n");

    const std::string_view werror[] = { "-Werror", path };
    clotho::test::check_error(lower_sources(werror), ErrorReason::Invocation, "unused variable");

    const std::string_view bad_override[] = { "-G", "nosuch=1", path };
    const LowerResult      r              = lower_sources(bad_override);
    CHECK_FALSE(r.ok);
    const auto error = std::ranges::find_if(r.diagnostics, [](const Diagnostic& d) {
        return d.severity == Severity::Error && d.message.find("nosuch") != std::string::npos;
    });
    REQUIRE_MESSAGE(error != r.diagnostics.end(), r.diagnostic_text());
    CHECK(error->reason == ErrorReason::Invocation);
}

TEST_CASE("text lowered for an editor is never coloured") {
    const LowerResult r = lower_text(kRefused);
    REQUIRE_FALSE(r.diagnostics.empty());
    for (const Diagnostic& d : r.diagnostics) {
        CHECK_FALSE(contains(d.rendered, kEsc));
    }
    CHECK_FALSE(contains(r.diagnostic_text(), kEsc));

    // A slang item, too: the buffer entry point is what the language server calls.
    const LowerResult slang_error = lower_buffer("a.sv", "module m;\n  initial a = b + 1;\nendmodule\n");
    REQUIRE_FALSE(slang_error.diagnostics.empty());
    CHECK_FALSE(contains(slang_error.diagnostic_text(), kEsc));
}

TEST_CASE("--color-diagnostics colours slang's items and Clotho's, and absence leaves both plain") {
    const Files        f;
    const std::string  refused = f.write("refused.sv", kRefused);
    const std::string  unused  = f.write("unused.sv", "module m;\n  int unused_var;\nendmodule\n");

    SUBCASE("a refusal") {
        const LowerResult plain = lower_args({ refused });
        REQUIRE_FALSE(plain.ok);
        CHECK_FALSE(contains(plain.diagnostic_text(), kEsc));

        const LowerResult colour = lower_args({ "--color-diagnostics", refused });
        REQUIRE_FALSE(colour.ok);
        CHECK(contains(colour.diagnostic_text(), kEsc));
        CHECK(contains(colour.diagnostics[0].message, "nonblocking assignment to a class property"));
        CHECK_FALSE(contains(colour.diagnostics[0].message, kEsc));
    }
    SUBCASE("a slang warning") {
        const LowerResult plain = lower_args({ unused });
        REQUIRE(plain.ok);
        REQUIRE_FALSE(plain.diagnostics.empty());
        CHECK_FALSE(contains(plain.diagnostic_text(), kEsc));

        const LowerResult colour = lower_args({ "--color-diagnostics", unused });
        REQUIRE(colour.ok);
        CHECK(contains(colour.diagnostic_text(), kEsc));
        // Colour is presentation only: the same item, the same structured fields.
        REQUIRE(colour.diagnostics.size() == plain.diagnostics.size());
        CHECK(colour.diagnostics[0].message == plain.diagnostics[0].message);
        CHECK(colour.diagnostics[0].code == plain.diagnostics[0].code);
    }
}

TEST_CASE("--diag-source, --diag-column and --diag-location shape a refusal like a slang error") {
    const Files        f;
    const std::string  refused = f.write("refused.sv", kRefused);

    SUBCASE("--diag-source=false drops the snippet") {
        const LowerResult r = lower_args({ "--diag-source=false", refused });
        REQUIRE_FALSE(r.ok);
        CHECK(contains(r.diagnostic_text(), ":5:5: error: "));
        CHECK_FALSE(contains(r.diagnostic_text(), "c.v <= 1;"));
    }
    SUBCASE("--diag-column=false drops the column") {
        const LowerResult r = lower_args({ "--diag-column=false", refused });
        REQUIRE_FALSE(r.ok);
        CHECK(contains(r.diagnostic_text(), ":5: error: "));
        CHECK(contains(r.diagnostic_text(), "c.v <= 1;"));
    }
    SUBCASE("--diag-location=false drops the location") {
        const LowerResult r = lower_args({ "--diag-location=false", refused });
        REQUIRE_FALSE(r.ok);
        CHECK(r.diagnostic_text().starts_with("error: "));
    }
    SUBCASE("--diag-option=false drops the code") {
        const LowerResult r = lower_args({ "--diag-option=false", refused });
        REQUIRE_FALSE(r.ok);
        CHECK_FALSE(contains(r.diagnostic_text(), "[unsupported-construct]"));
        CHECK(r.diagnostics[0].code == "unsupported-construct");
    }
}

TEST_CASE("a notice for a failure the Driver already printed is kept but not repeated") {
    const Files        f;
    const std::string  missing = (f.dir / "missing.sv").string();

    const LowerResult r = lower_args({ missing });
    CHECK_FALSE(r.ok);
    // Still an error, so a caller keying on it (the exit status) is unchanged.
    CHECK(has_error(r.diagnostics));
    REQUIRE_FALSE(r.diagnostics.empty());
    CHECK(r.diagnostics[0].reported);
    // But rendering says nothing: the Driver's "error: '...': No such file or
    // directory" is the whole message.
    CHECK(r.diagnostic_text().empty());
}

TEST_CASE("an invalid --top is reported once, not again as a missing top") {
    const Files        f;
    const std::string  two = f.write("two.sv", "module a; endmodule\nmodule b; endmodule\n");

    const LowerResult r = lower_args({ two, "--top", "c" });
    CHECK_FALSE(r.ok);
    CHECK(has_error(r.diagnostics));
    CHECK(contains(r.diagnostic_text(), "'c' is not a valid top-level module"));
    CHECK_FALSE(contains(r.diagnostic_text(), "no top-level modules found"));
    for (const Diagnostic& d : r.diagnostics) {
        CHECK(d.code != "missing-top");
    }
}

TEST_CASE("a design with no top at all still says so") {
    const Files        f;
    const std::string  pkg = f.write("pkg.sv", "package p; endpackage\n");

    // Only the redundant case is dropped: with no invalid --top to blame, the
    // missing-top warning is the one sentence that explains an empty design.
    const LowerResult r = lower_args({ pkg });
    CHECK(contains(r.diagnostic_text(), "no top-level modules found in design"));
}
