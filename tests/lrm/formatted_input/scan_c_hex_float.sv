// 21.3.4.3, Table 21-7: a floating-point number has decimal digits only, so the
// x of a C hexadecimal float ends the number.
module scan_c_hex_float;
  real a;
  string rest;
  integer code;
  initial begin
    a = 9.0;
    code = $sscanf("0x1p3", "%f%s", a, rest);
    $display("%0d %f %s", code, a, rest);
  end
endmodule
