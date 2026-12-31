// An argument of randomize() is random in the call even if it is not declared rand (18.11). The
// selected elements of q are then solved for: two 4-bit values that add up to 30 are 15 and 15.
module t;
  class C;
    int n = 30;
    int lo = 1, hi = 2;
    bit [3:0] q[$] = {1, 2, 4, 8};
    constraint c { n == q[lo:hi].sum() with (int'(item)); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize(q);
    $display("returned %0d: n %0d, q[1] %0d, q[2] %0d", ret, c.n, c.q[1], c.q[2]);
  end
endmodule
