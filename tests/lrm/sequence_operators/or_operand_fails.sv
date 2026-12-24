// or matches when one operand fails, whichever it is. From tick 0 the first
// operand fails at tick 1 and the second matches at tick 2; from tick 4 the first
// matches at tick 5 and the second fails at tick 6.
module top;
  bit clk, a, b, c, d;
  int tick;
  localparam bit [0:6] A = 7'b1000_100;
  localparam bit [0:6] B = 7'b0000_010;
  localparam bit [0:6] C = 7'b1000_100;
  localparam bit [0:6] D = 7'b0010_000;

  cover sequence (@(posedge clk) (a ##1 b) or (c ##2 d)) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 7; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick]; d = D[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
