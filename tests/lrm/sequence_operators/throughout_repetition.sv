// The left operand of throughout cannot be a repetition.
module top;
  bit clk, a, b, e;
  cover property (@(posedge clk) e[*2] throughout (a ##1 b)) $display("match");
endmodule
