// b[=2:3] matches from the second tick where b is true until just before the
// fourth, also at the ticks between the second and the third. b is true at ticks
// 1, 3, 5 and 8.
module top;
  bit clk, a, b;
  int tick;
  localparam bit [0:8] A = 9'b1000_0000_0;
  localparam bit [0:8] B = 9'b0101_0100_1;

  cover sequence (@(posedge clk) a ##1 b[=2:3]) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 9; tick++) begin
      a = A[tick]; b = B[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
