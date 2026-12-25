// 21.3.4.3, Table 21-7: the digits of a floating-point number are 0 to 9. Unlike
// b, o, d and h, the set has no underscore, so an underscore ends the number.
module scan_underscore;
  real a;
  string rest;
  integer code;
  initial begin
    code = $sscanf("1_5.5", "%f%s", a, rest);
    $display("%0d %f %s", code, a, rest);
  end
endmodule
