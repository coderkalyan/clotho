// Table 11-1: + takes integral and real operands, not strings.
module test;
  string s, t, y;
  initial begin
    s = "ab";
    t = "cd";
    y = s + t;
    $display("%s", y);
  end
endmodule
