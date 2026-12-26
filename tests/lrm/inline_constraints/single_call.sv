// Inline constraints belong to the call they are written at. A later call without them has
// only the constraints of the class (18.7).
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
    ret = c.randomize() with { x == 6; };
    $display("with: %0d, %0d", ret, c.x);
    repeat (1000) begin
      ret = c.randomize();
      if (ret != 1) ok = 0;
      seen[c.x] = 1;
    end
    $write("without: %0d, x:", ok);
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
