// In a ##1 b[=1] ##1 c, b is counted strictly between a and c, so b may be true
// again at the tick of c (tick 3). After a at 5, b is true twice before c.
module top;
  bit clk, a, b, c;
  int tick;
  localparam bit [0:8] A = 9'b1000_0100_0;
  localparam bit [0:8] B = 9'b0101_0011_0;
  localparam bit [0:8] C = 9'b0001_0000_1;

  cover property (@(posedge clk) a ##1 b[=1] ##1 c) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 9; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
