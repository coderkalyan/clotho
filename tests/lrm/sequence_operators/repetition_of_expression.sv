// Repetition applies to the whole expression before it: x == y[*2] is
// (x == y)[*2]. x and y are both 1 at tick 1 and both 0 at tick 2, and differ at
// ticks 5 and 6.
module top;
  bit clk, a, x, y, c;
  int tick;
  localparam bit [0:7] A = 8'b1000_1000;
  localparam bit [0:7] X = 8'b0100_0000;
  localparam bit [0:7] Y = 8'b0100_0110;
  localparam bit [0:7] C = 8'b0001_0001;

  cover property (@(posedge clk) a ##1 x == y[*2] ##1 c) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 8; tick++) begin
      a = A[tick]; x = X[tick]; y = Y[tick]; c = C[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
