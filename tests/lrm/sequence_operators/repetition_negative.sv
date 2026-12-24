// A repetition count cannot be negative.
module top;
  localparam int N = 3;
  bit clk, a, b;
  cover property (@(posedge clk) a ##1 b[*N - 4]) $display("match");
endmodule
