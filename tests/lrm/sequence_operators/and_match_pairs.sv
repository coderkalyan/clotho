// Each match of one operand of and is combined with each match of the other. The
// first operand matches at ticks 1, 2 and 3 and the second at tick 2: three
// matches, two of them ending at tick 2.
module top;
  bit clk, a, b, c, d;
  int tick;
  localparam bit [0:4] A = 5'b10000;
  localparam bit [0:4] B = 5'b01110;
  localparam bit [0:4] C = 5'b10000;
  localparam bit [0:4] D = 5'b00100;

  cover sequence (@(posedge clk) (a ##[1:3] b) and (c ##2 d)) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 5; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick]; d = D[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
