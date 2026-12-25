// 21.3.4.3, Table 21-7: f, e and g match the same floating-point format, with
// or without an exponent part.
module scan_e_f_g_same_input;
  real a, b;
  integer code;
  initial begin
    code = $sscanf("12.5 1.25e1", "%f %f", a, b);
    $display("f: %0d %f %f", code, a, b);
    code = $sscanf("12.5 1.25e1", "%e %e", a, b);
    $display("e: %0d %f %f", code, a, b);
    code = $sscanf("12.5 1.25e1", "%g %g", a, b);
    $display("g: %0d %f %f", code, a, b);
  end
endmodule
