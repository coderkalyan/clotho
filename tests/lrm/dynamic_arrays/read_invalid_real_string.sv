// 7.4.5, Table 7-1: a nonexistent real element reads 0.0 and a string element "".
module test;
  real r[];
  string s[];
  int i;
  initial begin
    r = new[1];
    s = new[1];
    r[0] = 1.5;
    s[0] = "hi";
    i = 1;
    $display("%.1f [%s]", r[i], s[i]);
  end
endmodule
