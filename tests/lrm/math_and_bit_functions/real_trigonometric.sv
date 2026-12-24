// 20.8.2, Table 20-4: trigonometric functions and their inverses, in radians,
// on variables, so that they are evaluated at run time.
module top;
  real x;
  initial begin
    x = 1.0;
    $display("sin %0.6f", $sin(x));
    $display("cos %0.6f", $cos(x));
    $display("tan %0.6f", $tan(x));
    x = 0.5;
    $display("asin %0.6f", $asin(x));
    $display("acos %0.6f", $acos(x));
    x = 1.0;
    $display("atan %0.6f", $atan(x));
  end
endmodule
