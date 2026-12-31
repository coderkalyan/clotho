// A guard with the size of a state array inside a random condition removes the dist if it is false.
// The index outside of the array in the weight is then no error (18.5.3, 18.5.12).
module t;
  class C;
    rand bit g, x;
    int w[];
    constraint c { if (g) { if (w.size() > 0) x dist {0 := w[0]}; } }
  endclass

  C c;

  // Each combination that is possible has probability 1/4 or more.
  function automatic void check(string name, C h);
    bit seen[2][2];
    bit failed;
    repeat (500)
      if (h.randomize() == 1) seen[h.g][h.x] = 1;
      else failed = 1;
    if (failed) $display("%s: a call failed", name);
    for (int i = 0; i < 2; i++) begin
      $write("%s: g=%0d x:", name, i);
      for (int j = 0; j < 2; j++) if (seen[i][j]) $write(" %0d", j);
      $write("\n");
    end
  endfunction

  initial begin
    c = new;
    check("size 0", c);
    c.w = new[1];
    c.w[0] = 2;
    check("size 1", c);
  end
endmodule
