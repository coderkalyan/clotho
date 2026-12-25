// 21.3.4.3: if the input ends after characters that match the conversion have been
// read, but before they form a number, that is a matching failure (0), not an input
// failure (-1).
module scan_unfinished_at_end;
  real a;
  integer code;
  initial begin
    a = 7.0;
    code = $sscanf("1e", "%f", a);
    $display("exponent letter: %0d %f", code, a);
    a = 7.0;
    code = $sscanf("1e+", "%f", a);
    $display("exponent sign: %0d %f", code, a);
    a = 7.0;
    code = $sscanf("-", "%f", a);
    $display("sign: %0d %f", code, a);
  end
endmodule
