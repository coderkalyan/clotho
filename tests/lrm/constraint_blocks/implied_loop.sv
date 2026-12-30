// A random condition applies to all iterations: m = 1 leaves only x = 2.
module top;
  class C;
    rand bit m;
    rand bit [1:0] x;
    int q[$] = {0, 1, 3};
    constraint c { m -> foreach (q[i]) x != q[i]; }
  endclass

  C c;
  bit [7:0] seen;  // indexed by {m, x}
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[{c.m, c.x}] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
