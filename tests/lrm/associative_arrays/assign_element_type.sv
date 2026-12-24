// 7.9.9: element types need to be equivalent; byte is only assignment compatible.
module top;
  int a[int], b[int], c[byte], w[*];
  byte s[int];
  int d[], q[$];
  initial begin
    b[4] = 40;
    q = {1, 2, 3};
    a = s;
    d = q[0:1];
    $display("%0d %0d", a.num(), d.size());
  end
endmodule
