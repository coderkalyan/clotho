// The left operand of throughout cannot be an instance of a named sequence.
module top;
  bit clk, a, b, c, d;
  sequence q;
    c ##1 d;
  endsequence
  cover property (@(posedge clk) q throughout (a ##1 b)) $display("match");
endmodule
