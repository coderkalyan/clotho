// and binds tighter than or: a or b and c matches where a is true (tick 1) and
// where b and c are (tick 2), not where only b is (tick 3).
module top;
  bit clk, a, b, c;
  int tick;
  localparam bit [0:3] A = 4'b0100;
  localparam bit [0:3] B = 4'b0011;
  localparam bit [0:3] C = 4'b0010;

  cover sequence (@(posedge clk) a or b and c) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 4; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
