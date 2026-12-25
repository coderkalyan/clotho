// 21.3.4.3: an input field ends when the maximum field width is exhausted. The
// sign, the point and the exponent part belong to the field; leading white space
// does not.
module scan_width;
  real a, b;
  integer code;
  initial begin
    code = $sscanf("3.14159", "%4f%f", a, b);
    $display("point: %0d %f %f", code, a, b);
    code = $sscanf("-3.14159", "%4f%f", a, b);
    $display("sign: %0d %f %f", code, a, b);
    code = $sscanf("1e15", "%3f%f", a, b);
    $display("exponent: %0d %f %f", code, a, b);
    code = $sscanf("   3.14159", "%4f%f", a, b);
    $display("leading blanks: %0d %f %f", code, a, b);
  end
endmodule
