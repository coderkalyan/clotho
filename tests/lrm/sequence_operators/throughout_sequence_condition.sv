// The left operand of throughout is an expression, not a sequence.
module top;
  bit clk, a, b, e;
  cover property (@(posedge clk) (e ##1 e) throughout (a ##1 b)) $display("match");
endmodule
