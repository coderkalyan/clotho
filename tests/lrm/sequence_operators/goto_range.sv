// b[->2:3] matches at the second and at the third tick where b is true, not between
// them and not at the fourth. b is true at ticks 0, 1, 3, 5 and 7; the repetition
// starts at tick 1.
module top;
  bit clk, a, b;
  int tick;
  localparam bit [0:7] A = 8'b1000_0000;
  localparam bit [0:7] B = 8'b1101_0101;

  cover sequence (@(posedge clk) a ##1 b[->2:3]) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 8; tick++) begin
      a = A[tick]; b = B[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
