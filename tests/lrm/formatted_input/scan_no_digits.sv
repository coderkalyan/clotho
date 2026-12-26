// 21.3.4.3, Table 21-7: the optional sign is followed by a string of digits. A
// sign or an exponent without them is a matching failure and assigns nothing.
module scan_no_digits;
  real a;
  integer code;
  initial begin
    a = 9.0;
    code = $sscanf("-x", "%f", a);
    $display("sign then letter: %0d %f", code, a);
    a = 9.0;
    code = $sscanf("- 5", "%f", a);
    $display("sign then blank: %0d %f", code, a);
    a = 9.0;
    code = $sscanf("e5", "%f", a);
    $display("exponent only: %0d %f", code, a);
  end
endmodule
