// The upper bound of a delay range cannot be less than the lower one.
module top;
  bit clk, a, b;
  cover property (@(posedge clk) a ##[3:1] b) $display("match");
endmodule
