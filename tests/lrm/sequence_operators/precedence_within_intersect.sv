// within binds tighter than intersect. Grouped the other way, a ##2 b intersect c
// asks for equal lengths of three ticks and one, and cannot match.
module top;
  bit clk, a, b, c, d, e;
  int tick;
  localparam bit [0:3] A = 4'b1000;
  localparam bit [0:3] B = 4'b0010;
  localparam bit [0:3] C = 4'b0100;
  localparam bit [0:3] D = 4'b1000;
  localparam bit [0:3] E = 4'b0010;

  cover property (@(posedge clk) a ##2 b intersect c within d ##2 e) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 4; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick]; d = D[tick]; e = E[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
