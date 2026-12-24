// 11.8.1: the type of an expression does not depend on the left-hand side, so
// assigning to a real does not make an integer division a real one.
// 11.6.1, a ruling: a real has no bit length, so it gives the expression no size
// either, and a 4-bit sum loses its carry.
module test;
  int  seven = 7, two = 2;
  logic [3:0] a = 4'd9, b = 4'd8;
  real r;
  initial begin
    r = seven / two;
    $display("7 / 2 = %0.1f", r);
    r = a + b;
    $display("4-bit 9 + 8 = %0.1f", r);
  end
endmodule
