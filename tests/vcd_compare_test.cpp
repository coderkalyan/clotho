// The waveform comparison the differential corpus uses (Vcd.h). Hand-written VCD
// pairs; the expected verdicts follow from what Vcd.h promises to compare and from
// LRM 21.7.2.2 (Tables 21-8 and 21-9, shortened vector values).

#include <doctest/doctest.h>

#include <set>
#include <string>

#include "Vcd.h"

namespace vcd_compare_test {

namespace vcd = clotho::test::vcd;

std::string header(const char* timescale, const char* vars) {
    return std::string("$date today $end\n$timescale ") + timescale + " $end\n$scope module tb $end\n" + vars +
           "$upscope $end\n$enddefinitions $end\n";
}

std::string diff(const std::string& got, const std::string& want, std::set<std::string> unmatched = {}) {
    return vcd::compare(vcd::parse(got), vcd::parse(want), unmatched);
}

TEST_CASE("vcd comparison: equal waveforms in different time units agree") {
    const std::string ns = header("1ns", "$var reg 4 ! c $end\n") + "#0\nb0 !\n#5\nb1 !\n#10\nb10 !\n";
    const std::string ps =
      header("1 ps", "$var reg 4 # c [3:0] $end\n") + "#0\n$dumpvars\nb0000 #\n$end\n#5000\nb1 #\n#10000\nb10 #\n";
    CHECK(diff(ns, ps).empty());
}

TEST_CASE("vcd comparison: only the last value of a time step counts") {
    const std::string settled = header("1ns", "$var wire 1 ! q $end\n") + "#0\n0!\n#5\n0!\n";
    const std::string glitch  = header("1ns", "$var wire 1 ! q $end\n") + "#0\n0!\n#5\n1!\n0!\n";
    CHECK(diff(settled, glitch).empty());
}

TEST_CASE("vcd comparison: a one-bit difference at one time step is found, with its time and signal") {
    const std::string want = header("1ns", "$var reg 4 ! c $end\n") + "#0\nb0 !\n#5\nb1 !\n#10\nb10 !\n";
    const std::string got  = header("1ns", "$var reg 4 ! c $end\n") + "#0\nb0 !\n#5\nb11 !\n#10\nb10 !\n";
    const std::string d    = diff(got, want);
    CHECK(d.find("tb.c") != std::string::npos);
    CHECK(d.find("5000000 fs") != std::string::npos);
    CHECK(d.find("clotho 0011, icarus 0001") != std::string::npos);
}

TEST_CASE("vcd comparison: abbreviated vectors widen as 21.7.2.2 says") {
    const std::string full = header("1ns", "$var reg 4 ! a $end\n$var reg 4 \" b $end\n$var reg 3 # c $end\n") +
                             "#0\nb0001 !\nbxxxx \"\nbzz1 #\n";
    const std::string brief =
      header("1ns", "$var reg 4 ! a $end\n$var reg 4 \" b $end\n$var reg 3 # c $end\n") + "#0\nb1 !\nbx \"\nbz1 #\n";
    CHECK(diff(full, brief).empty());
    const std::string wrong =
      header("1ns", "$var reg 4 ! a $end\n$var reg 4 \" b $end\n$var reg 3 # c $end\n") + "#0\nb1 !\nbx \"\nb01 #\n";
    CHECK(diff(full, wrong).find("tb.c") != std::string::npos);
}

TEST_CASE("vcd comparison: a signal only one side dumps is a difference unless listed") {
    const std::string both = header("1ns", "$var reg 1 ! a $end\n$var reg 1 \" mem $end\n") + "#0\n0!\n1\"\n";
    const std::string one  = header("1ns", "$var reg 1 ! a $end\n") + "#0\n0!\n";
    CHECK(diff(both, one).find("tb.mem is dumped by clotho but not by icarus") != std::string::npos);
    CHECK(diff(one, both).find("tb.mem is dumped by icarus but not by clotho") != std::string::npos);
    CHECK(diff(both, one, { "tb.mem" }).empty());
}

TEST_CASE("vcd comparison: an unmatched pattern's * covers any run of characters, and only that") {
    const std::string words =
      header("1ns", "$var reg 1 ! a $end\n$var reg 1 \" m[0] $end\n$var reg 1 # m[12] $end\n") + "#0\n0!\n1\"\n0#\n";
    const std::string none = header("1ns", "$var reg 1 ! a $end\n") + "#0\n0!\n";
    CHECK(diff(words, none, { "tb.m[*" }).empty());
    CHECK(diff(words, none, { "tb.m[*]" }).empty());
    CHECK(diff(words, none, { "tb.m[1*" }).find("tb.m[0] is dumped by clotho") != std::string::npos);
    CHECK(diff(words, none, { "tb.n*" }).find("tb.m[0] is dumped by clotho") != std::string::npos);
}

TEST_CASE("vcd comparison: a scheduling-dependent signal's values are not compared, its presence is") {
    const std::string got  = header("1ns", "$var reg 1 ! a $end\n$var reg 5 \" f.rd $end\n") + "#0\n0!\nb1 \"\n";
    const std::string want = header("1ns", "$var reg 1 ! a $end\n$var reg 5 \" f.rd $end\n") + "#0\n0!\nb1000 \"\n";
    CHECK(vcd::compare(vcd::parse(got), vcd::parse(want), {}).find("tb.f.rd") != std::string::npos);
    CHECK(vcd::compare(vcd::parse(got), vcd::parse(want), {}, { "tb.f.*" }).empty());
    const std::string missing = header("1ns", "$var reg 1 ! a $end\n") + "#0\n0!\n";
    CHECK(vcd::compare(vcd::parse(missing), vcd::parse(want), {}, { "tb.f.*" }).find("tb.f.rd is dumped by icarus") !=
          std::string::npos);
}

TEST_CASE("vcd comparison: widths must agree, parameters are left out") {
    const std::string four =
      header("1ns", "$var reg 4 ! c $end\n$var parameter 32 \" W $end\n") + "#0\nb0 !\nb100 \"\n";
    const std::string five = header("1ns", "$var reg 5 ! c $end\n") + "#0\nb0 !\n";
    CHECK(diff(four, five).find("4 bits wide in clotho's dump, 5 in icarus's") != std::string::npos);
    const std::string four_no_param = header("1ns", "$var reg 4 ! c $end\n") + "#0\nb0 !\n";
    CHECK(diff(four, four_no_param).empty());
}

TEST_CASE("vcd comparison: a change after the other file ends is a difference") {
    const std::string longer  = header("1ns", "$var reg 1 ! a $end\n") + "#0\n0!\n#20\n1!\n";
    const std::string shorter = header("1ns", "$var reg 1 ! a $end\n") + "#0\n0!\n";
    CHECK(diff(longer, shorter).find("tb.a at 20000000 fs") != std::string::npos);
}

TEST_CASE("vcd comparison: times past 2^64 femtoseconds keep their order") {
    // 1 s units: #20000 is 2e19 fs, already past what 64 bits hold.
    const std::string want = header("1s", "$var reg 1 ! a $end\n") + "#0\n0!\n#20000\n1!\n#30000\n0!\n";
    const std::string got  = header("1s", "$var reg 1 ! a $end\n") + "#0\n0!\n#20000\n1!\n#40000\n0!\n";
    CHECK(diff(got, want).find("tb.a at 30000000000000000000 fs: clotho 1, icarus 0") != std::string::npos);
}

} // namespace vcd_compare_test
