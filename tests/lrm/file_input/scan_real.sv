// Table 21-7: %f, %e and %g all match the same floating-point format: optional
// sign, digits with an optional point, optional exponent with e or E.
module top;
  integer code;
  real r;
  initial begin
    code = $sscanf("3.25", "%f", r);   $display("f %0d %f", code, r);
    code = $sscanf("-15e1", "%f", r);  $display("f %0d %f", code, r);
    code = $sscanf("7", "%e", r);      $display("e %0d %f", code, r);
    code = $sscanf("+25E-2", "%e", r); $display("e %0d %f", code, r);
    code = $sscanf("1.5e+2", "%g", r); $display("g %0d %f", code, r);
    code = $sscanf("-0.5", "%g", r);   $display("g %0d %f", code, r);
  end
endmodule
