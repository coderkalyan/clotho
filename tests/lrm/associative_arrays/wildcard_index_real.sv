// 7.8.1: a real is not an integral index and is not converted to one.
module top;
  int a[*];
  string s;
  real r;
  int i;
  initial begin
    s = "A";
    r = 1.0;
    i = 1;
    a[r] = 5;
    $display("num %0d", a.num());
  end
endmodule
