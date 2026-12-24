// A.8.3: a unary operator applies to a primary, and - a is not one unless it
// is in parentheses.
module test;
  int a, y;
  initial begin
    a = 5;
    y = - - a;
    $display("%0d", y);
  end
endmodule
