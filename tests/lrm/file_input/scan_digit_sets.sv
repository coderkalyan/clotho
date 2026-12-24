// Table 21-7: each integer conversion stops at the first character outside its
// own set of digits. For %d, x is a digit only when it is the whole number.
module top;
  integer code, a, b;
  logic [7:0] c;
  initial begin
    code = $sscanf("102", "%b%d", a, b);  $display("b %0d %0b %0d", code, a, b);
    code = $sscanf("178", "%o%d", a, b);  $display("o %0d %0o %0d", code, a, b);
    code = $sscanf("19a", "%d%c", a, c);  $display("d %0d %0d %c", code, a, c);
    code = $sscanf("19x", "%d%c", a, c);  $display("d %0d %0d %c", code, a, c);
    code = $sscanf("fA9g", "%h%c", a, c); $display("h %0d %0h %c", code, a, c);
    code = $sscanf("7eg", "%x%c", a, c);  $display("x %0d %0h %c", code, a, c);
  end
endmodule
