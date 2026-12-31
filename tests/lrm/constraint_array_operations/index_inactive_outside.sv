// An inactive index is state (18.8), so an index outside the array is an error from state alone. A
// random guard does not discard it (Figure 18-3, applied to !b || body by a ruling). The call
// returns 0, although b == 0 would do if y were random, and changes nothing (18.6.3).
module t;
  class C;
    rand bit b;
    rand bit [2:0] y;
    rand bit [3:0] n;
    int a[4] = '{5, 0, 0, 0};
    constraint c { b -> a[y] == 5; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.b = 1;
    c.y = 7;
    c.n = 9;
    c.y.rand_mode(0);
    ret = c.randomize();
    $display("returned %0d: b %0d, y %0d, n %0d", ret, c.b, c.y, c.n);
  end
endmodule
