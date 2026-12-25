// 7.9.9: the source needs the same index type, not just another integral one.
module top;
  int a[int], b[int], c[byte], w[*];
  byte s[int];
  int d[], q[$];
  initial begin
    b[4] = 40;
    q = {1, 2, 3};
    a = c;
    d = q[0:1];
    $display("%0d %0d", a.num(), d.size());
  end
endmodule
