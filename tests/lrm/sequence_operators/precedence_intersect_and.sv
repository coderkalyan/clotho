// intersect binds tighter than and. Grouped the other way, the and ends at tick 2
// and d at tick 0, and their lengths differ.
module top;
  bit clk, a, b, c, d;
  int tick;
  localparam bit [0:3] A = 4'b1000;
  localparam bit [0:3] B = 4'b0010;
  localparam bit [0:3] C = 4'b1000;
  localparam bit [0:3] D = 4'b1000;

  cover sequence (@(posedge clk) a ##2 b and c intersect d) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 4; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick]; d = D[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
