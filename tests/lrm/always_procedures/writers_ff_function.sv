// 9.2.2.4: a variable assigned within a function that always_ff calls counts as
// assigned by the always_ff.
module top;
  logic clk;
  int d;
  int q; function void f(); q <= d; endfunction always_ff @(posedge clk) f(); initial q = 0;
endmodule
