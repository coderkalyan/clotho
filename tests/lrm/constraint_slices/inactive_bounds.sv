// A variable declared rand is state while its rand_mode is 0 (18.8), so it can then be a bound of
// a slice with a fixed value. The call does not change it. and() == 15 holds only if every
// selected element is 15.
module t;
  class C;
    rand bit [3:0] q[$] = {0, 0, 0, 0};
    rand int lo, hi;
    constraint c { q[lo:hi].and() == 4'hF; }
  endclass

  C c;
  bit failed;
  bit varies[4];

  initial begin
    c = new;
    c.lo.rand_mode(0);
    c.hi.rand_mode(0);
    c.lo = 1;
    c.hi = 2;
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      foreach (varies[i]) if (c.q[i] != 15) varies[i] = 1;
    end
    $write("[%0d:%0d] failed %0d, always 15:", c.lo, c.hi, failed);
    foreach (varies[i]) if (!varies[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
