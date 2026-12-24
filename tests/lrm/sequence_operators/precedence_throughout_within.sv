// throughout binds tighter than within: e throughout a within b ##2 c needs e
// only at the tick of a. e is true only there from tick 0 to 2, and everywhere but
// there from tick 4 to 6.
module top;
  bit clk, a, b, c, e;
  int tick;
  localparam bit [0:6] A = 7'b0100_010;
  localparam bit [0:6] B = 7'b1000_100;
  localparam bit [0:6] C = 7'b0010_001;
  localparam bit [0:6] E = 7'b0100_101;

  cover property (@(posedge clk) e throughout a within b ##2 c) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 7; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick]; e = E[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
