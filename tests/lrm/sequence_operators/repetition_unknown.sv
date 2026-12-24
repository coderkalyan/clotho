// A repetition count with an x bit is not a non-negative integer.
module top;
  localparam logic [3:0] N = 4'b0x01;
  bit clk, a, b;
  cover property (@(posedge clk) a ##1 b[*N]) $display("match");
endmodule
