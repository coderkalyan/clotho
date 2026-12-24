// The condition of throughout has to be true at every tick of the match. e is false
// at the first tick, the middle one and the last one of three attempts in turn,
// true for all of the fourth, from tick 9 to 11, and x in the middle of the fifth.
module top;
  bit clk, a, b;
  logic e;
  int tick;
  localparam bit [0:14] A = 15'b100_100_100_100_100;
  localparam bit [0:14] B = 15'b001_001_001_001_001;
  localparam logic [0:14] E = 15'b011_101_110_111_1x1;

  cover property (@(posedge clk) e throughout (a ##2 b)) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 15; tick++) begin
      a = A[tick]; b = B[tick]; e = E[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
