// ## associates to the left: a ##1 b[*0] is a, and ##0 c then needs c at the tick
// of a, as at tick 0. After a at 2, c comes one tick later.
module top;
  bit clk, a, b, c;
  int tick;
  localparam bit [0:3] A = 4'b1010;
  localparam bit [0:3] C = 4'b1001;

  cover property (@(posedge clk) a ##1 b[*0] ##0 c) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 4; tick++) begin
      a = A[tick]; c = C[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
