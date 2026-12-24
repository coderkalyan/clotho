// The maximum number of iterations cannot be less than the minimum.
module top;
  bit clk, a, b;
  cover property (@(posedge clk) a ##1 b[*3:1]) $display("match");
endmodule
