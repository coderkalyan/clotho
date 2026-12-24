// A cycle delay has to be a constant expression.
module top;
  int n = 2;
  bit clk, a, b;
  cover property (@(posedge clk) a ##n b) $display("match");
endmodule
