// A soft constraint that is discarded does not take those of lower priority with it: x < 4 is
// discarded for x > 3, and x is still odd (18.5.13, 18.5.13.1).
module t;
  class C;
    rand bit [2:0] x;
    constraint c { soft x[0] == 1; soft x < 4; soft x > 3; }
  endclass

  C c;
  bit seen[8];
  bit failed;

  initial begin
    c = new;
    repeat (1000)
      if (c.randomize() == 1) seen[c.x] = 1;
      else failed = 1;
    if (failed) $display("a call failed");
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
