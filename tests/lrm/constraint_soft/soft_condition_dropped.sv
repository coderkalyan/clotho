// A constraint after soft is soft under a condition too: it is discarded if the condition has to be
// true and a hard constraint contradicts it (18.5.13, 18.5.5).
module t;
  class C;
    rand bit g;
    rand bit [1:0] x;
    constraint c { g -> soft x == 0; g == 1; x != 0; }
  endclass

  C c;
  bit seen[4];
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
