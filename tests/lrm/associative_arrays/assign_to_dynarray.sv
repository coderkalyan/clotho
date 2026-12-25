// 7.9.9: an associative array cannot be assigned to another kind of array.
module top;
  int a[int], b[int], c[byte], w[*];
  byte s[int];
  int d[], q[$];
  initial begin
    b[4] = 40;
    q = {1, 2, 3};
    a = b;
    d = a;
    $display("%0d %0d", a.num(), d.size());
  end
endmodule
