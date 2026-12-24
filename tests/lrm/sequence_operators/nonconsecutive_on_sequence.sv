// Nonconsecutive repetition applies only to a Boolean expression.
module top;
  bit clk, a, b;
  cover property (@(posedge clk) (a ##1 b)[=2]) $display("match");
endmodule
