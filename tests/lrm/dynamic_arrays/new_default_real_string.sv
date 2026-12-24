// 7.5.1, Table 6-7: new real elements are 0.0 and new string elements are "".
module test;
  real r[];
  string s[];
  initial begin
    r = new[2];
    s = new[2];
    $display("%.1f", r[1]);
    $display("[%s] %0d", s[1], s[1].len());
    r[1] = 2.5;
    s[1] = "hi";
    $display("%.1f %.1f [%s] [%s]", r[0], r[1], s[0], s[1]);
  end
endmodule
