// 21.3.4.3 with 6.12: a number below the normal range of the destination, but not
// below its smallest subnormal value, is stored as the nearest subnormal value.
// 1e-40 is 71362.4 times 2**-149, and 71362 is 116c2 in hexadecimal.
module scan_subnormal;
  real a;
  shortreal s;
  integer code;
  initial begin
    code = $sscanf("5e-324 1e-40", "%f %f", a, s);
    $display("%0d %h %h", code, $realtobits(a), $shortrealtobits(s));
  end
endmodule
