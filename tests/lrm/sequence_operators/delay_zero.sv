// ##0 starts the second sequence at the tick where the first ends: b and c are
// needed together, as at tick 1. From tick 4, c comes one tick after b.
module top;
  bit clk, a, b, c, d;
  int tick;
  localparam bit [0:7] A = 8'b1000_1000;
  localparam bit [0:7] B = 8'b0100_0100;
  localparam bit [0:7] C = 8'b0100_0010;
  localparam bit [0:7] D = 8'b0010_0001;

  cover property (@(posedge clk) (a ##1 b) ##0 (c ##1 d)) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 8; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick]; d = D[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
