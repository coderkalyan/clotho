// A.8.3: legal twin of illegal_double_unary_minus: a parenthesized operand, and
// a unary minus after a binary one.
module test;
  int a, y;
  initial begin
    a = 5;
    y = - (- a);
    $display("%0d", y);
    y = a - - a;
    $display("%0d", y);
  end
endmodule
