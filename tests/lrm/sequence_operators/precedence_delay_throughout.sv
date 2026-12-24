// ## binds tighter than throughout: e throughout a ##1 b needs e at the tick of b
// too. e is false there at tick 1 and true at tick 4.
module top;
  bit clk, a, b, e;
  int tick;
  localparam bit [0:5] A = 6'b100100;
  localparam bit [0:5] B = 6'b010010;
  localparam bit [0:5] E = 6'b100110;

  cover property (@(posedge clk) e throughout a ##1 b) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 6; tick++) begin
      a = A[tick]; b = B[tick]; e = E[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
