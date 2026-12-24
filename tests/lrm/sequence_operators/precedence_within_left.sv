// within associates to the left: a has to lie inside b ##2 c, not merely inside
// d ##4 e. a at tick 1 lies outside 2 to 4; a at tick 9 lies inside 8 to 10.
module top;
  bit clk, a, b, c, d, e;
  int tick;
  localparam bit [0:11] A = 12'b0100_0000_0100;
  localparam bit [0:11] B = 12'b0010_0000_1000;
  localparam bit [0:11] C = 12'b0000_1000_0010;
  localparam bit [0:11] D = 12'b1000_0010_0000;
  localparam bit [0:11] E = 12'b0000_1000_0010;

  cover property (@(posedge clk) a within b ##2 c within d ##4 e) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 12; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick]; d = D[tick]; e = E[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
