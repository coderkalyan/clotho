// soft applies to one constraint of a constraint set. The one before it stays hard and is not
// discarded for the soft one (18.5.13, 18.5.6).
module t;
  class C;
    rand bit [3:0] x;
    bit m;
    constraint c { if (m) { x < 4; soft x == 9; } }
  endclass

  C c;
  bit seen[16];
  bit failed;

  initial begin
    c = new;
    c.m = 1;
    repeat (1000)
      if (c.randomize() == 1) seen[c.x] = 1;
      else failed = 1;
    if (failed) $display("a call failed");
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
