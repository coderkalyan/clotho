// Pure-SystemVerilog replacement for rocket-chip's plusarg_reader blackbox
// (src/main/resources/vsrc/plusarg_reader.v, kept in ../rtl_replaced/).
//
// The original reads its value with $value$plusargs(FORMAT, myplus), where FORMAT
// is a module parameter; clotho requires a string literal there ("$value$plusargs
// user_string must be a string literal"). rocket-chip uses it for two knobs only
// (+tilelink_timeout=N, +max_core_cycles=N), both off at their default of 0, and
// this workload passes no plusargs. This returns DEFAULT, exactly what the
// original's `ifdef SYNTHESIS branch and its no-plusarg path do.
module plusarg_reader #(
   parameter FORMAT="borked=%d",
   parameter WIDTH=1,
   parameter [WIDTH-1:0] DEFAULT=0
) (
   output [WIDTH-1:0] out
);

  assign out = DEFAULT;

endmodule
