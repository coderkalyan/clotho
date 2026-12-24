// 20.8.2, Table 20-4: hyperbolic functions and their inverses, on variables,
// so that they are evaluated at run time.
module top;
  real x;
  initial begin
    x = 1.0;
    $display("sinh %0.6f", $sinh(x));
    $display("cosh %0.6f", $cosh(x));
    $display("tanh %0.6f", $tanh(x));
    $display("asinh %0.6f", $asinh(x));
    x = 2.0;
    $display("acosh %0.6f", $acosh(x));
    x = 0.5;
    $display("atanh %0.6f", $atanh(x));
  end
endmodule
