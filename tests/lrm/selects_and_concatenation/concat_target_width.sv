// 11.6.1, 11.8.3: the right-hand side is evaluated at the total width of a
// concatenation target, so the sum keeps its carry.
module t;
  logic       carry;
  logic [3:0] sum;
  logic [3:0] a = 4'hF;
  logic [3:0] b = 4'h2;
  initial begin
    {carry, sum} = a + b;
    $display("%b %b", carry, sum);
  end
endmodule
