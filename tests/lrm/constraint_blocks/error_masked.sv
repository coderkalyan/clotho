// A division by a random 0 that &&, ||, -> or an unselected ?: arm masks does not exclude
// the combination (request: ruling on evaluation errors; 11.4.7, 11.4.11).
module t;
  class P;
    rand bit [1:0] a, b;

    function void show(string name);
      bit seen[4][4];
      repeat (1000) if (this.randomize() == 1) seen[a][b] = 1;
      $write("%s:", name);
      foreach (seen[i, j]) if (seen[i][j]) $write(" %0d%0d", i, j);
      $write("\n");
    endfunction
  endclass

  class And extends P;
    constraint c { !(b != 0 && a / b == 1); }
  endclass

  class Or extends P;
    constraint c { b == 0 || a / b == 1; }
  endclass

  class Implies extends P;
    constraint c { b != 0 -> a / b == 1; }
  endclass

  class Conditional extends P;
    constraint c { b == 0 ? a == 3 : a / b == 1; }
  endclass

  And n;
  Or o;
  Implies m;
  Conditional q;

  initial begin
    n = new;
    o = new;
    m = new;
    q = new;
    n.show("&&");
    o.show("||");
    m.show("->");
    q.show("?:");
  end
endmodule
