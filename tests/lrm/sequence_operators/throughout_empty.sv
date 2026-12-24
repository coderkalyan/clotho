// An empty match has no tick at which the condition of throughout could fail. e is
// false at tick 1, where c follows a directly, and at tick 4, where b would match.
module top;
  bit clk, a, b, c, e;
  int tick;
  localparam bit [0:5] A = 6'b100100;
  localparam bit [0:5] B = 6'b000010;
  localparam bit [0:5] C = 6'b010001;
  localparam bit [0:5] E = 6'b100100;

  cover property (@(posedge clk) a ##1 (e throughout b[*0:1]) ##1 c) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 6; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick]; e = E[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
