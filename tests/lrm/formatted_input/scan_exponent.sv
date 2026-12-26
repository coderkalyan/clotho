// 21.3.4.3, Table 21-7: the exponent part is e or E, an optional sign, then
// digits.
module scan_exponent;
  real a, b, c;
  integer code;
  initial begin
    code = $sscanf("2.5E2 2.5e+2 2.5e-2", "%f %f %f", a, b, c);
    $display("%0d %f %f %f", code, a, b, c);
  end
endmodule
