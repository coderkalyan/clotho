// 21.3.4.3 with 6.12.1: x and z digits match an integer conversion, and each x or z
// bit counts as zero when the value is converted to real.
module scan_xz_into_real;
  real a, b, c;
  integer code;
  initial begin
    a = 7.0; b = 7.0; c = 7.0;
    code = $sscanf("x 1x 1z1", "%d %h %b", a, b, c);
    $display("%0d %f %f %f", code, a, b, c);
  end
endmodule
