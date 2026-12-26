// An empty loop variable skips its dimension, so j iterates over the second one, which has
// 3 elements (18.5.7.1).
module t;
  class C;
    rand bit [7:0] m[2][3];
    constraint c { foreach (m[, j]) m[1][j] == j + 100; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: %0d %0d %0d", ret, c.m[1][0], c.m[1][1], c.m[1][2]);
  end
endmodule
