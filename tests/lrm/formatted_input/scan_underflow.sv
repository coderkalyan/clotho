// 21.3.4.3 with 6.12: a number too small for the real or shortreal destination
// becomes the nearest value, a zero of the same sign, and counts as assigned.
module scan_underflow;
  real a, b;
  shortreal s;
  integer code;
  initial begin
    a = 7.0; b = 7.0; s = 7.0;
    code = $sscanf("1e-400 -1e-400 1e-60", "%f %f %f", a, b, s);
    $display("%0d", code);
    $display("%h %h", $realtobits(a), $realtobits(b));
    $display("%h", $shortrealtobits(s));
  end
endmodule
