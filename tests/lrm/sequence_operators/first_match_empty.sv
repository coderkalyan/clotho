// The first match of b[*0:2] is the empty one, so c has to come right after a, as
// at tick 5. At tick 2 it comes after one tick of b.
module top;
  bit clk, a, b, c;
  int tick;
  localparam bit [0:5] A = 6'b100010;
  localparam bit [0:5] B = 6'b010000;
  localparam bit [0:5] C = 6'b001001;

  cover property (@(posedge clk) a ##1 first_match(b[*0:2]) ##1 c) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 6; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
