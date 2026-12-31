// A guard with -> inside a random implication removes the dist if it is false. The null handle in a
// range bound and in an item is then no error (18.5.3, 18.5.5, 18.5.12).
module t;
  class Values;
    int lo = 2;
    int single = 0;
  endclass

  class C;
    rand bit g;
    rand bit [1:0] x;
    Values p;
    constraint c { g -> { (p != null) -> x dist {[p.lo:3] := 1, p.single := 1}; } }
  endclass

  C c;

  // Each combination that is possible has probability 1/8 or more.
  function automatic void check(string name, C h);
    bit seen[2][4];
    bit failed;
    repeat (500)
      if (h.randomize() == 1) seen[h.g][h.x] = 1;
      else failed = 1;
    if (failed) $display("%s: a call failed", name);
    for (int i = 0; i < 2; i++) begin
      $write("%s: g=%0d x:", name, i);
      for (int j = 0; j < 4; j++) if (seen[i][j]) $write(" %0d", j);
      $write("\n");
    end
  endfunction

  initial begin
    c = new;
    check("null", c);
    c.p = new;
    check("object", c);
  end
endmodule
