// The outer variable takes the keys 4 and 9; each key has its own queue size.
module top;
  class C;
    rand bit [2:0] x;
    int m[int][$];
    constraint c { foreach (m[k, j]) x != m[k][j]; }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    c.m[4] = {1, 2};
    c.m[9] = {5};
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
