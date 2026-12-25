// 7.9.9: another kind of array cannot be assigned to an associative array.
module top;
  int a[int], b[int], c[byte], w[*];
  byte s[int];
  int d[], q[$];
  initial begin
    b[4] = 40;
    q = {1, 2, 3};
    a = q;
    d = q[0:1];
    $display("%0d %0d", a.num(), d.size());
  end
endmodule
