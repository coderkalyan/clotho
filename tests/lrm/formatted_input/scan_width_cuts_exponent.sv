// 21.3.4.3 c): the field ends when the maximum width is exhausted. If that leaves
// an exponent without digits, the field is not a number: a matching failure.
module scan_width_cuts_exponent;
  real a;
  string rest;
  integer code;
  initial begin
    a = 7.0; rest = "old";
    code = $sscanf("1e5", "%2f%s", a, rest);
    $display("%0d %f %s", code, a, rest);
  end
endmodule
