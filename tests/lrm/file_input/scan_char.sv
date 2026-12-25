// 21.3.4.3, Table 21-7: %c does not skip white space; it returns the next
// character as is, and only one, whatever the maximum width.
module top;
  integer code;
  logic [7:0] a, b, c, d;
  initial begin
    code = $sscanf("a b\n", "%c%c%c%c", a, b, c, d);
    $display("white space %0d %0d %0d %0d %0d", code, a, b, c, d);
    code = $sscanf("abc", "%3c%c", a, b);
    $display("width %0d %c %c", code, a, b);
  end
endmodule
