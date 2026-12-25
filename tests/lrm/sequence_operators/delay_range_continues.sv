// Every delay in a range is followed further. b is true at ticks 1, 2 and 3, and
// only the match at tick 2, neither the first nor the last, is followed by c.
module top;
  bit clk, a, b, c;
  int tick;
  localparam bit [0:4] A = 5'b10000;
  localparam bit [0:4] B = 5'b01110;
  localparam bit [0:4] C = 5'b00010;

  cover property (@(posedge clk) a ##[1:3] b ##1 c) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 5; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
