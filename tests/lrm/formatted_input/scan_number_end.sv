// 21.3.4.3: an input field extends to the next inappropriate character. In the
// format of Table 21-7 that is a second point, a point in the exponent, a second
// exponent, or a sign that does not start the number or its exponent.
module scan_number_end;
  real a, b;
  string rest;
  integer code;
  initial begin
    code = $sscanf("1.2.3", "%f%s", a, rest);
    $display("second point: %0d %f %s", code, a, rest);
    code = $sscanf("1e2.5", "%f%s", a, rest);
    $display("point in exponent: %0d %f %s", code, a, rest);
    code = $sscanf("1e2e3", "%f%s", a, rest);
    $display("second exponent: %0d %f %s", code, a, rest);
    code = $sscanf("1.5-2.5", "%f%f", a, b);
    $display("sign: %0d %f %f", code, a, b);
  end
endmodule
