// b[=0] is a stretch of ticks where b is false. Between a and c, b is false at
// tick 1 and true at tick 5.
module top;
  bit clk, a, b, c;
  int tick;
  localparam bit [0:6] A = 7'b1000_100;
  localparam bit [0:6] B = 7'b0000_010;
  localparam bit [0:6] C = 7'b0010_001;

  cover property (@(posedge clk) a ##1 b[=0] ##1 c) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 7; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
