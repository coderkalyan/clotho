// Goto repetition does not apply to an instance of a named sequence.
module top;
  bit clk, a, b, c;
  sequence q;
    b ##1 c;
  endsequence
  cover property (@(posedge clk) a ##1 q[->2]) $display("match");
endmodule
