// 21.3.4.3: a field ends when its maximum width is exhausted. Leading white
// space is not part of the field; a sign is.
module top;
  integer code, a, b, c;
  string s, t;
  initial begin
    code = $sscanf("12345", "%2d%3d", a, b);
    $display("d %0d %0d %0d", code, a, b);
    code = $sscanf("10117ff", "%3b%2o%2h", a, b, c);
    $display("b o h %0d %0b %0o %0h", code, a, b, c);
    code = $sscanf("abcdefghijkl", "%10s%s", s, t);
    $display("s %0d %s %s", code, s, t);
    code = $sscanf("   678", "%2d%d", a, b);
    $display("space %0d %0d %0d", code, a, b);
    code = $sscanf("-12", "%2d%d", a, b);
    $display("sign %0d %0d %0d", code, a, b);
  end
endmodule
