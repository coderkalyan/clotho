// The set of a dist that a random condition implies restricts x only where the condition is true
// (18.5.3, 18.5.5).
module t;
  class C;
    rand bit g;
    rand bit [1:0] x;
    constraint c { g -> x dist {1 := 1, 2 := 1}; }
  endclass

  C c;
  bit seen[2][4];
  bit failed;

  initial begin
    c = new;
    repeat (1000)
      if (c.randomize() == 1) seen[c.g][c.x] = 1;
      else failed = 1;
    if (failed) $display("a call failed");
    foreach (seen[i, j]) if (seen[i][j]) $display("g=%0d x=%0d", i, j);
  end
endmodule
