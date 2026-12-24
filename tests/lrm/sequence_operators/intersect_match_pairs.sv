// Every pair of equally long matches is a match of intersect. The operands match
// at ticks 1 to 3 and at ticks 2 to 4.
module top;
  bit clk, a, b, c, d;
  int tick;
  localparam bit [0:5] A = 6'b100000;
  localparam bit [0:5] B = 6'b011110;
  localparam bit [0:5] C = 6'b100000;
  localparam bit [0:5] D = 6'b011110;

  cover sequence (@(posedge clk) (a ##[1:3] b) intersect (c ##[2:4] d)) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 6; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick]; d = D[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
