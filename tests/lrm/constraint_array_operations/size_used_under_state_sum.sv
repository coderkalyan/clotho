// The size of `b` is used only where the sum of the state array `a` is 0, which it is not.
// `b` therefore keeps its size, also where a sum over a random array is described before the
// one over `a` (18.4, 18.5.12).
module t;
  class C;
    int a[];
    rand int r[];
    rand int b[];
    constraint c {
      r.sum() > 0;
      a.sum() != 0 || b.size() == 2;
      foreach (r[i]) r[i] inside {[1:3]};
      foreach (b[i]) b[i] inside {[10:20]};
    }
  endclass

  C c;
  bit failed, bad_r, bad_b;

  initial begin
    c = new;
    c.a = '{5};
    c.r = new[2];
    repeat (100) begin
      c.b = new[3];
      if (c.randomize() != 1) failed = 1;
      if (c.r.size() != 2 || c.r.sum() <= 0) bad_r = 1;
      foreach (c.r[i]) if (!(c.r[i] inside {[1:3]})) bad_r = 1;
      if (c.b.size() != 3) bad_b = 1;
      foreach (c.b[i]) if (!(c.b[i] inside {[10:20]})) bad_b = 1;
    end
    $display("failed: %0d", failed);
    $display("wrong r: %0d", bad_r);
    $display("wrong b: %0d", bad_b);
  end
endmodule
