// 11.3.2, Table 11-2: arithmetic, shift, relational, equality and bitwise & bind in
// that order, tightest first.
module t;
  logic [7:0] n0 = 0, n1 = 1, n2 = 2, n3 = 3, n5 = 5, n6 = 6;
  logic [7:0] r;
  initial begin
    r = n1 + n2 << n1;
    $display("1 + 2 << 1: %0d", r);
    r = n5 < n3 << n1;
    $display("5 < 3 << 1: %0d", r);
    r = n0 == n5 < n0;
    $display("0 == 5 < 0: %0d", r);
    r = n6 & n3 == n2;
    $display("6 & 3 == 2: %0d", r);
  end
endmodule
