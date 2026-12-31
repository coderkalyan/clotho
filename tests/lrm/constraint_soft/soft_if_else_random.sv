// The soft constraints of the two branches of an if-else do not contradict each other, so both are
// kept and each holds where its branch applies (18.5.6, 18.5.13.1).
module t;
  class C;
    rand bit g;
    rand bit [1:0] x;
    constraint c { if (g) soft x == 1; else soft x == 2; }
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
