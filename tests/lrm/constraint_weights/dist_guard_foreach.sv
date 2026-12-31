// In a foreach under a random condition, a guard with the loop variable removes the dist of the
// elements for which it is false. The index outside of w is then no error (18.5.3, 18.5.7.1, 18.5.12).
module t;
  class C;
    rand bit g;
    rand bit a[3];
    int w[];
    constraint c { if (g) foreach (a[i]) if (i < w.size()) a[i] dist {1 := w[i]}; }
  endclass

  C c;
  bit seen[2][8];
  bit failed;

  // w has weights for a[0] and a[1] only, so a[2] is unconstrained. The number printed has a[2] as
  // its highest bit. Each combination that is possible has probability 1/10.
  initial begin
    c = new;
    c.w = new[2];
    c.w[0] = 2;
    c.w[1] = 5;
    repeat (500)
      if (c.randomize() == 1) seen[c.g][{c.a[2], c.a[1], c.a[0]}] = 1;
      else failed = 1;
    if (failed) $display("a call failed");
    for (int i = 0; i < 2; i++) begin
      $write("g=%0d a:", i);
      for (int j = 0; j < 8; j++) if (seen[i][j]) $write(" %0d", j);
      $write("\n");
    end
  end
endmodule
