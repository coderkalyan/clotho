// An ordering does not change the solutions and cannot make the call fail: the variable that is
// solved first only takes values for which the later one has a solution (18.5.9).
module t;
  class C;
    rand bit [3:0] x;
    rand bit [1:0] y;
    constraint c { x == 3 * y; }
    constraint order { solve x before y; }
  endclass

  C c;
  bit seen[16];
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
