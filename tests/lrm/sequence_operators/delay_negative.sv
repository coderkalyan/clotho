// A cycle delay cannot be negative.
module top;
  localparam int N = 3;
  bit clk, a, b;
  cover property (@(posedge clk) a ##(N - 4) b) $display("match");
endmodule
