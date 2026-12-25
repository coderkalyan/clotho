// 21.3.4.3: %F, %E and %G mean the same as %f, %e and %g.
module scan_uppercase;
  real a, b, c;
  integer code;
  initial begin
    code = $sscanf("1.5 2.5 3.5", "%F %E %G", a, b, c);
    $display("%0d %f %f %f", code, a, b, c);
  end
endmodule
