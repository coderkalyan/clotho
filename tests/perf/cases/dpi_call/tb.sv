// DPI-C round-trip micro (tier 11). Definitions: ref.py (header) and dpi.c.
//
// Per clock edge: CALLS calls of an int->int import folded into a running checksum, then one
// string->string import folded in. Final line is pinned by case.toml from ref.py.
module tb;
  import "DPI-C" function int dpi_step(input int x);
  import "DPI-C" function string dpi_pick(input string s);

  localparam int CYCLES = 20000000;
  localparam int CALLS = 8;

  reg clk = 1'b0;
  always #5 clk = ~clk;

`ifdef BENCH_MARKS
  bench_marker bench_marker_i (.clk(clk));
`endif

  string keys[16];
  int x;
  bit [31:0] acc;
  string s;

  initial begin
    for (int k = 0; k < 16; k++) keys[k] = $sformatf("key%0d", k);
    x = 1;
    acc = 32'h811c9dc5;
    for (int n = 0; n < CYCLES; n++) begin
      @(posedge clk);
      for (int c = 0; c < CALLS; c++) begin
        x = dpi_step(x);
        acc = (acc * 31) ^ 32'(x);
      end
      s = dpi_pick(keys[n & 15]);
      acc = (acc * 31) ^ 32'(s.len()) ^ 32'(s.getc(0));
    end
    $display("DPI_CALL cycles=%0d int_calls=%0d str_calls=%0d acc=%08x", CYCLES, CALLS * CYCLES,
             CYCLES, acc);
    $finish;
  end
endmodule
