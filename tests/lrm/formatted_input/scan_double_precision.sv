// 21.3.4.3 with 6.12 and 5.7.2: a real is an IEEE 754 double, so the number read
// is the double nearest to the text. Above 2**53 = 9007199254740992 the doubles are
// 2 apart.
module scan_double_precision;
  real a, b, c;
  integer code;
  initial begin
    code = $sscanf("0.1 2394.26331 9007199254740992.9", "%f %f %f", a, b, c);
    $display("%0d %b %b %b", code, a == 0.1, b == 2394.26331,
             c == 9007199254740992.0);
  end
endmodule
