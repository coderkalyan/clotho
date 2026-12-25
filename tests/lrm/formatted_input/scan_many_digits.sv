// 21.3.4.3, Table 21-7: the string of digits has no length limit, on either side
// of the point, and the exponent applies to the number as a whole.
module scan_many_digits;
  real a, b;
  integer code;
  initial begin
    // 1 and 30 zeros: 1e30
    code = $sscanf({"1", {30{"0"}}}, "%f", a);
    $display("%0d %b", code, a > 0.99e30 && a < 1.01e30);
    // 400 zeros after the point, then 15e401: 1.5
    code = $sscanf({"0.", {400{"0"}}, "15e401"}, "%f", b);
    $display("%0d %f", code, b);
  end
endmodule
