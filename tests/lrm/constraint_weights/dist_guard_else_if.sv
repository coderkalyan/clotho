// A guard of state variables in an else if after a random condition removes the dist if it is false.
// The null handle in the weight is then no error (18.5.3, 18.5.6, 18.5.12).
module t;
  class Weights;
    int w = 2;
  endclass

  class C;
    rand bit g, x;
    Weights p;
    constraint c {
      if (g) x == 0;
      else if (p != null) x dist {1 := p.w};
    }
  endclass

  C c;

  // Each combination that is possible has probability 1/3 or more.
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
    check("null", c);
    c.p = new;
    check("object", c);
  end
endmodule
