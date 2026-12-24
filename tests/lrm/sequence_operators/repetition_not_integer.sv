// A repetition count has to be an integer.
module top;
  bit clk, a, b;
  cover property (@(posedge clk) a ##1 b[*1.5]) $display("match");
endmodule
