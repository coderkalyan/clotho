// 6.20.7: a parameter that is $ makes the upper bound of a cycle delay range unbounded.
module m #(parameter MAX = 1) (input logic clk, a, b);
  int fails = 0;
  assert property (@(posedge clk) a |-> ##[1:MAX] b) else fails++;
endmodule
module top;
  logic clk = 0;
  logic a = 0;
  logic b = 0;
  m #(2) limited(clk, a, b);
  m #($) unlimited(clk, a, b);
  initial begin
    for (int i = 0; i < 8; i++) begin
      a = (i == 1);
      b = (i == 5);
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%0d %0d", limited.fails, unlimited.fails);
  end
endmodule
