// ## binds tighter than throughout, so a ##1 e, a sequence, is its left operand.
module top;
  bit clk, a, b, e;
  cover property (@(posedge clk) a ##1 e throughout b) $display("match");
endmodule
