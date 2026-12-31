// The constraints of all active random objects are solved together (18.5.8). The block in D
// applies to each object with its own queue and bounds, and the block in C combines the queue of
// one object with the bound of the other. and() == 15 holds only if every selected element is
// 15, and or() == 0 only if every one is 0.
module t;
  class D;
    rand bit [3:0] q[$] = {0, 0, 0, 0};
    int lo, hi;
    constraint c { q[lo:hi].and() == 4'hF; }
  endclass

  class C;
    rand D a, b;
    constraint c { a.q[b.lo:$].or() == 0; }

    function new();
      a = new;
      a.lo = 0;
      a.hi = 1;
      b = new;
      b.lo = 2;
      b.hi = 2;
    endfunction
  endclass

  C c;
  bit failed, wrong_a;
  bit varies[4];

  initial begin
    c = new;
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a.q[0] != 15 || c.a.q[1] != 15 || c.a.q[2] != 0 || c.a.q[3] != 0) wrong_a = 1;
      foreach (varies[i]) if (c.b.q[i] != 15) varies[i] = 1;
    end
    $display("failed %0d, a differs from 15 15 0 0: %0d", failed, wrong_a);
    $write("b always 15:");
    foreach (varies[i]) if (!varies[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
