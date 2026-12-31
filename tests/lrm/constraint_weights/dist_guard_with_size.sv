// A false guard inside a random condition also removes a dist with its errors if the class constrains
// the size of an array, which is solved before the other constraints (18.5.3, 18.5.7.1, 18.5.12).
module t;
  class Weights;
    int w = 2;
  endclass

  class C;
    rand bit g, x;
    rand bit a[];
    Weights p;
    constraint sizes { a.size() == 2; }
    constraint c { if (g) { if (p != null) x dist {0 := p.w}; } }
  endclass

  C c;
  bit seen[2][2];
  bit failed;

  // Each combination of g and x has probability 1/4.
  initial begin
    c = new;
    repeat (500)
      if (c.randomize() == 1 && c.a.size() == 2) seen[c.g][c.x] = 1;
      else failed = 1;
    if (failed) $display("a call failed");
    for (int i = 0; i < 2; i++) begin
      $write("g=%0d x:", i);
      for (int j = 0; j < 2; j++) if (seen[i][j]) $write(" %0d", j);
      $write("\n");
    end
  end
endmodule
