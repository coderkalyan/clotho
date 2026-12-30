// The guard i > 0 removes the constraint with a[-1] although it is inside an
// implication with a random condition. With m = 1 the bits alternate.
module top;
  class C;
    rand bit m;
    rand bit a[3];
    constraint c { m -> foreach (a[i]) i > 0 -> a[i] != a[i - 1]; }
  endclass

  C c;
  bit [15:0] seen;  // indexed by {m, a[0], a[1], a[2]}
  int fails;

  initial begin
    c = new;
    repeat (600) begin
      if (c.randomize() != 1) fails++;
      seen[{c.m, c.a[0], c.a[1], c.a[2]}] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
