// A variable of the caller can be a member of a unique group. The random members then
// differ from its value (18.5.4, 18.7).
module t;
  class C;
    rand bit [1:0] x, y;
  endclass

  C c;
  bit [1:0] used = 2;
  int ret;
  bit seen[4];
  bit ok;

  initial begin
    c = new;
    ok = 1;
    repeat (1000) begin
      ret = c.randomize() with { unique {x, y, used}; };
      if (ret != 1 || c.x == c.y || c.y == 2 || used != 2) ok = 0;
      seen[c.x] = 1;
    end
    $write("unique: %0d, x:", ok);
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
