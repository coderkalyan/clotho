// A repetition count has to be a constant expression.
module top;
  int n = 2;
  bit clk, a, b;
  cover property (@(posedge clk) a ##1 b[*n]) $display("match");
endmodule
