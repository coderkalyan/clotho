// throughout associates to the right, so conditions can be stacked and all have to
// hold. f is false at tick 1, e at tick 4; both hold from tick 6 to 8.
module top;
  bit clk, a, b, e, f;
  int tick;
  localparam bit [0:8] A = 9'b100_100_100;
  localparam bit [0:8] B = 9'b001_001_001;
  localparam bit [0:8] E = 9'b111_101_111;
  localparam bit [0:8] F = 9'b101_111_111;

  cover property (@(posedge clk) e throughout f throughout a ##2 b) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 9; tick++) begin
      a = A[tick]; b = B[tick]; e = E[tick]; f = F[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
