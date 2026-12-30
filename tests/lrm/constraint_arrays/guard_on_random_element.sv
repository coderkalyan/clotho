// A condition on a random element is solved together with the constraint it
// implies: b[i] is 0 in the solutions with a[i] > 1 and free in the others.
module top;
  class C;
    rand bit [1:0] a[2], b[2];
    constraint c { foreach (a[i]) a[i] > 1 -> b[i] == 0; }
  endclass

  C c;
  bit [15:0] seen[2];  // indexed by {a[i], b[i]}
  int fails;

  initial begin
    c = new;
    repeat (600) begin
      if (c.randomize() != 1) fails++;
      foreach (seen[i]) seen[i][{c.a[i], c.b[i]}] = 1;
    end
    $display("fails=%0d", fails);
    foreach (seen[i]) $display("%0d: seen=%b", i, seen[i]);
  end
endmodule
