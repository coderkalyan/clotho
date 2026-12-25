// 21.3.4.3, 13.5: $sscanf receives the values of its source and its format, so either
// variable can also be a destination without disturbing the items after it.
module top;
  integer code;
  string s, t, fmt;
  int n;
  initial begin
    s = "ab cd";
    code = $sscanf(s, "%s %s", s, t);
    $display("source %0d %s %s", code, s, t);
    fmt = "%s %d";
    code = $sscanf("hi 7", fmt, fmt, n);
    $display("format %0d %s %0d", code, fmt, n);
  end
endmodule
