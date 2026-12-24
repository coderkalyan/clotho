// 4.9.3, 11.4.12: the whole right-hand side is computed before any operand of
// the target changes.
module t;
  logic [3:0] a = 4'h3;
  logic [7:0] b = 8'hC5;
  initial begin
    {a, b} = {b, a};
    $display("%h %h", a, b);
  end
endmodule
