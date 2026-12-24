// b[*2:$] keeps its minimum: with b true at ticks 1 to 3, c at ticks 1 and 2 is
// too early, and c at tick 5 is too late.
module top;
  bit clk, a, b, c;
  int tick;
  localparam bit [0:5] A = 6'b100000;
  localparam bit [0:5] B = 6'b011100;
  localparam bit [0:5] C = 6'b011111;

  cover sequence (@(posedge clk) a ##1 b[*2:$] ##1 c) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 6; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
