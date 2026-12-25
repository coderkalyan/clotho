// Table 21-7: an underscore is part of a %b, %o, %d or %h number; it has no
// value (5.7.1).
module top;
  integer code, n;
  initial begin
    code = $sscanf("1_01", "%b", n);  $display("%0d %0b", code, n);
    code = $sscanf("1_7", "%o", n);   $display("%0d %0o", code, n);
    code = $sscanf("1_000", "%d", n); $display("%0d %0d", code, n);
    code = $sscanf("f_e", "%h", n);   $display("%0d %0h", code, n);
  end
endmodule
