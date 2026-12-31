// A soft constraint is one expression and is discarded as a whole: y is free, although only the
// part on x is contradicted (18.5.13).
module t;
  class C;
    rand bit [1:0] x, y;
    constraint c { soft x == 1 && y == 2; x == 3; }
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    repeat (1000)
      if (c.randomize() == 1) seen[c.y] = 1;
      else failed = 1;
    if (failed) $display("a call failed");
    $write("y:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
