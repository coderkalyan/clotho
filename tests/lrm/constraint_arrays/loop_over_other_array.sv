// The loop iterates over a, and its body also refers to the longer array b.
// b[0] is in no constraint.
module top;
  class C;
    rand bit [1:0] a[2], b[3];
    constraint c { foreach (a[i]) b[i + 1] > a[i]; }
  endclass

  C c;
  bit [3:0] seen_a[2], seen_b[3];
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      foreach (seen_a[i]) seen_a[i][c.a[i]] = 1;
      foreach (seen_b[i]) seen_b[i][c.b[i]] = 1;
    end
    $display("fails=%0d", fails);
    foreach (seen_a[i]) $display("a[%0d] seen=%b", i, seen_a[i]);
    foreach (seen_b[i]) $display("b[%0d] seen=%b", i, seen_b[i]);
  end
endmodule
