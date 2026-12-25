// 7.8.1: a string variable is not an integral index, though a literal is accepted.
module top;
  int a[*];
  string s;
  real r;
  int i;
  initial begin
    s = "A";
    r = 1.0;
    i = 1;
    a[s] = 5;
    $display("num %0d", a.num());
  end
endmodule
