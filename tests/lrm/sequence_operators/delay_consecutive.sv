// Two delays in a row add up: a ##1 ##1 b is a ##2 b. After a at 0, b is true
// one and three ticks later; after a at 4, two ticks later.
module top;
  bit clk, a, b;
  int tick;
  localparam bit [0:7] A = 8'b1000_1000;
  localparam bit [0:7] B = 8'b0101_0010;

  cover property (@(posedge clk) a ##1 ##1 b) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 8; tick++) begin
      a = A[tick]; b = B[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
