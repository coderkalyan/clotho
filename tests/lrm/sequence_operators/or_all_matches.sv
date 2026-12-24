// Each match of either operand is a match of or. The first operand matches at
// ticks 1, 2 and 3 and the second at tick 2, where there are two matches.
module top;
  bit clk, a, b, c, d;
  int tick;
  localparam bit [0:4] A = 5'b10000;
  localparam bit [0:4] B = 5'b01110;
  localparam bit [0:4] C = 5'b10000;
  localparam bit [0:4] D = 5'b00100;

  cover sequence (@(posedge clk) (a ##[1:3] b) or (c ##2 d)) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 5; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick]; d = D[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
