// A reduction uses the current value of each inactive element, whether the whole array or one
// element is inactive, and the call does not change it (18.8).
module t;
  class C;
    rand int n;
    rand bit [3:0] a[3];
    constraint c { n == a.sum() with (int'(item)); }
  endclass

  C c;
  int ret;
  bit failed, wrong, changed, active_changes;

  initial begin
    c = new;
    c.a = '{1, 2, 3};
    c.a.rand_mode(0);
    ret = c.randomize();
    $display("array inactive: %0d, sum %0d of %0d %0d %0d", ret, c.n, c.a[0], c.a[1], c.a[2]);

    c.a.rand_mode(1);
    c.a[1].rand_mode(0);
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (c.n != int'(c.a[0]) + int'(c.a[1]) + int'(c.a[2])) wrong = 1;
      if (c.a[1] != 2) changed = 1;
      if (c.a[0] != 1) active_changes = 1;
    end
    $display("element inactive: failed %0d, wrong sum %0d", failed, wrong);
    $display("inactive element changes: %0d, active element changes: %0d", changed, active_changes);
  end
endmodule
