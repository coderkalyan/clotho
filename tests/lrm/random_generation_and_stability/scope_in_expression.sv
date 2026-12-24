// 18.12, 18.7: a call with constraints is an expression and can be an operand
// on either side of an operator.
module top;
  int a, n;

  initial begin
    n = 10 + std::randomize(a) with { a == 4; };
    $display("right operand: n=%0d a=%0d", n, a);
    n = std::randomize(a) with { a == 5; } + 20;
    $display("left operand: n=%0d a=%0d", n, a);
    if (!std::randomize(a) with { a == 6; a == 7; })
      $display("negated: a=%0d", a);
  end
endmodule
