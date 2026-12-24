// The inner sequence may start where the outer one starts and end where it ends,
// but not reach outside, and the match ends with the outer one. The outer sequence
// spans ticks 0-3, 6-9, 12-15 and 18-21; the inner one 0-1, 8-9, 15-16 and 17-18.
module top;
  bit clk, a, b, c, d;
  int tick;
  localparam bit [0:23] A = 24'b100000_100000_100000_100000;
  localparam bit [0:23] D = 24'b000100_000100_000100_000100;
  localparam bit [0:23] B = 24'b100000_001000_000101_000000;
  localparam bit [0:23] C = 24'b010000_000100_000010_100000;

  cover property (@(posedge clk) (b ##1 c) within (a ##3 d)) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 24; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick]; d = D[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
