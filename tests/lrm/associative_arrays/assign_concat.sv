// 10.10: an unpacked array concatenation, even an empty one, shall not be assigned
// to an associative array.
module top;
  int a[int], b[int], c[byte];
  string s[int];
  int d[], q[$];
  initial begin
    b[4] = 40;
    q = {1, 2, 3};
    a = {};
    d = q[0:1];
    $display("%0d %0d", a.num(), d.size());
  end
endmodule
