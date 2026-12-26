// 21.3.4.3 with 6.12.1 and 11.8.1: the rounded value is signed and as wide as it
// needs to be, so in a wide variable a negative one is sign-extended and one above
// 64 bits is complete. 1e20 is exact as a real.
module scan_real_into_wide;
  logic [95:0] a, b;
  integer code;
  initial begin
    code = $sscanf("-2.5 1e20", "%f %f", a, b);
    $display("%0d", code);
    $display("%h", a);
    $display("%h", b);
  end
endmodule
