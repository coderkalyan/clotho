// The elements of an inactive random array are state (18.8), so the x they hold is an evaluation
// error in a reduction (18.3).
module t;
  class C;
    rand bit [3:0] n;
    rand logic [3:0] a[2];
    constraint c { n == a.sum(); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.n = 5;
    c.a.rand_mode(0);
    ret = c.randomize();
    $display("returned %0d: %0d %b %b", ret, c.n, c.a[0], c.a[1]);
  end
endmodule
