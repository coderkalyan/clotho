// and has no match when either operand has none. From tick 0 only the first
// operand matches, from tick 4 only the second, from tick 8 both.
module top;
  bit clk, a, b, c, d;
  int tick;
  localparam bit [0:11] A = 12'b1000_1000_1000;
  localparam bit [0:11] B = 12'b0100_0000_0100;
  localparam bit [0:11] C = 12'b1000_1000_1000;
  localparam bit [0:11] D = 12'b0000_0010_0010;

  cover sequence (@(posedge clk) (a ##1 b) and (c ##2 d)) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 12; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick]; d = D[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
