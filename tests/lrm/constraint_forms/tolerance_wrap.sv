// The bounds have the type of the center, so in 4 bits they are taken modulo 16, and are
// swapped if that leaves the first one greater. 2 +/- 3 gives 15 and 5, and 14 +/- 3 gives 11
// and 1 (11.4.13).
module t;
  class C;
    rand bit [3:0] x, y, a;
    constraint by_constant { x inside {[4'd2 +/- 3]}; }
    constraint center { a inside {2, 14}; }
    constraint by_random { y inside {[a +/- 3]}; }
  endclass

  C c;
  bit seen_x[16];
  bit seen_y[16][16];
  bit failed;

  initial begin
    c = new;
    repeat (2000) begin
      if (c.randomize() != 1) failed = 1;
      seen_x[c.x] = 1;
      seen_y[c.a][c.y] = 1;
    end
    $display("failed: %0d", failed);
    $write("constant 2:");
    foreach (seen_x[i]) if (seen_x[i]) $write(" %0d", i);
    $write("\n");
    for (int a = 2; a <= 14; a += 12) begin
      $write("random %0d:", a);
      for (int i = 0; i < 16; i++) if (seen_y[a][i]) $write(" %0d", i);
      $write("\n");
    end
  end
endmodule
