// The inline constraints are applied along with those of the class (18.7).
module t;
  class C;
    rand bit [3:0] x;
    constraint low { x < 8; }
  endclass

  C c;
  int ret;
  bit seen[16];
  bit ok;

  initial begin
    c = new;
    ok = 1;
    repeat (1000) begin
      ret = c.randomize() with { x > 5; };
      if (ret != 1) ok = 0;
      seen[c.x] = 1;
    end
    $write("returned 1: %0d, x:", ok);
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
