// A multibit expression is true when it is nonzero, as a constraint, as the left side of
// an implication and as an if condition (18.5, 18.5.5, 18.5.6).
module t;
  class P;
    rand bit [1:0] a;
    rand bit b;

    function void show(string name);
      bit seen[4][2];
      int bad = 0;
      repeat (1000) if (this.randomize() == 1) seen[a][b] = 1; else bad++;
      $write("%s failed: %0d\n", name, bad);
      $write("%s:", name);
      foreach (seen[i, j]) if (seen[i][j]) $write(" %0d%0d", i, j);
      $write("\n");
    endfunction
  endclass

  class Plain extends P;
    constraint c { a; }
  endclass

  class Implies extends P;
    constraint c { a -> b; }
  endclass

  class IfElse extends P;
    constraint c { if (a) b; else !b; }
  endclass

  Plain p;
  Implies m;
  IfElse e;

  initial begin
    p = new;
    m = new;
    e = new;
    p.show("expression");
    m.show("implication");
    e.show("if-else");
  end
endmodule
