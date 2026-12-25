// 11.3.1 with Table 11-1: + - * / and the unary signs take real operands, also
// mixed with integral ones, and give a real.
module top;
  real a, b;
  int  n;
  initial begin
    a = 7.5;
    b = 2.0;
    n = 2;
    $display("binary %.2f %.2f %.2f %.2f", a + b, a - b, a * b, a / b);
    $display("mixed %.2f %.2f %.2f %.2f", n + a, n - a, n * a, a / n);
    $display("unary %.2f %.2f", +a, -a);
  end
endmodule
