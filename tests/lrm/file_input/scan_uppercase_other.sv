// 21.3.4.3, Table 21-7: the remaining conversion codes in uppercase are the same
// as in lowercase.
`timescale 1ns/1ns
module top;
  integer code, n;
  real f, e, g;
  realtime t;
  logic v;
  logic [31:0] w;
  string s;
  initial begin
    code = $sscanf("1f", "%X", n);
    $display("X %0d %0h", code, n);
    code = $sscanf("1.5 2.5 3.5", "%F %E %G", f, e, g);
    $display("F E G %0d %f %f %f", code, f, e, g);
    code = $sscanf("5", "%T", t);
    $display("T %0d %f", code, t);
    code = $sscanf("St1", "%V", v);
    $display("V %0d %b", code, v);
    code = $sscanf("7", "%M%d", s, n);
    $display("M %s %0d", s, n);
    code = $sscanf("AAAA", "%U", w);
    $display("U %0d %h", code, w);
    code = $sscanf("ZZZZ<<<<", "%Z", w);
    $display("Z %0d %b", code, w);
  end
endmodule
