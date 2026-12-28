// A loop in the block covers the elements that an array of the object holds, random or not,
// when no constraint sizes it (18.4, 18.5.7.1).
module t;
  class C;
    rand bit [7:0] q[$];
    rand bit [7:0] d[];
    int limits[$];
    rand bit [7:0] x;
  endclass
  C c;
  int ret;
  initial begin
    c = new;
    c.q = '{0, 0};
    c.d = new[3];
    c.limits = '{9, 7};
    ret = c.randomize() with {
      foreach (q[i]) q[i] == i + 5;
      foreach (d[i]) d[i] == q[0];
      foreach (limits[i]) x < limits[i];
      x > 5;
    };
    $display("returned %0d: %0d %0d, %0d %0d %0d, %0d", ret, c.q[0], c.q[1], c.d[0], c.d[1], c.d[2], c.x);
  end
endmodule
