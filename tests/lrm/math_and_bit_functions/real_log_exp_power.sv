// 20.8.2, Table 20-4: logarithms, exponential, square root and power, on
// variables, so that they are evaluated at run time.
module top;
  real x, y;
  initial begin
    x = 10.0;
    $display("ln %0.6f", $ln(x));
    x = 2.0;
    y = 3.0;
    $display("log10 %0.6f", $log10(x));
    $display("sqrt %0.6f", $sqrt(x));
    $display("pow %0.6f", $pow(x, y));
    x = 1.0;
    $display("exp %0.6f", $exp(x));
    x = 2.0;
    y = 0.5;
    $display("pow fraction %0.6f", $pow(x, y));
    x = -2.0;
    y = 3.0;
    $display("pow negative base %0.6f", $pow(x, y));
  end
endmodule
