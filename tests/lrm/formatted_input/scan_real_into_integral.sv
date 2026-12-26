// 21.3.4.3 with 6.12.1: a real number stored in an integral variable is rounded to
// the nearest integer, halves away from zero.
module scan_real_into_integral;
  integer a, b, c;
  integer code;
  initial begin
    code = $sscanf("2.5 -2.5 2.4", "%f %f %f", a, b, c);
    $display("%0d %0d %0d %0d", code, a, b, c);
  end
endmodule
