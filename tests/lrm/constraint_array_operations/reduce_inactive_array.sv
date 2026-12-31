// A reduction uses the current values of an inactive array, which the call leaves unchanged
// (18.8).
module t;
  class C;
    rand int n;
    rand bit [3:0] a[3];
    constraint c { n == a.sum() with (int'(item)); }
  endclass

  C c = new;
  int ret;

  initial begin
    c.a = '{1, 2, 3};
    c.a.rand_mode(0);
    ret = c.randomize();
    $display("%0d: %0d of %0d %0d %0d", ret, c.n, c.a[0], c.a[1], c.a[2]);
  end
endmodule
