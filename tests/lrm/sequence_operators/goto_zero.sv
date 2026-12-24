// b[->0] is empty, so a ##1 b[->0] ##1 c is a ##1 c. After a at 3, c comes only
// after an occurrence of b.
module top;
  bit clk, a, b, c;
  int tick;
  localparam bit [0:5] A = 6'b100100;
  localparam bit [0:5] B = 6'b010010;
  localparam bit [0:5] C = 6'b010001;

  cover property (@(posedge clk) a ##1 b[->0] ##1 c) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 6; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
