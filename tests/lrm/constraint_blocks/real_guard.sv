// A real expression is a truth value in a guard: any nonzero value is true (LRM 18.5.5, 18.5.6).
module t;
  class C;
    rand bit [1:0] x;
    real r = 0.25;
    constraint c { if (r) x == 3; else x == 1; }
  endclass

  C c;
  bit seen[4];

  initial begin
    c = new;
    repeat (50) if (c.randomize() == 1) seen[c.x] = 1;
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
