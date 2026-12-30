// An array that is not declared rand is random in a call that names it as an
// argument, and state again in the next call without arguments.
module top;
  class C;
    bit [1:0] a[3];
    rand bit [1:0] x;
    constraint c { foreach (a[i]) a[i] != x; }
  endclass

  C c;
  bit [3:0] seen_a[3], seen_x;
  int fails;

  initial begin
    c = new;

    c.x = 2;
    repeat (400) begin
      if (c.randomize(a) != 1) fails++;
      foreach (seen_a[i]) seen_a[i][c.a[i]] = 1;
      seen_x[c.x] = 1;
    end
    $display("randomize(a): fails=%0d x=%b", fails, seen_x);
    foreach (seen_a[i]) $display("  a[%0d]=%b", i, seen_a[i]);

    fails = 0;
    seen_x = 0;
    foreach (seen_a[i]) seen_a[i] = 0;
    c.a = '{1, 3, 1};
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      foreach (seen_a[i]) seen_a[i][c.a[i]] = 1;
      seen_x[c.x] = 1;
    end
    $display("randomize(): fails=%0d x=%b", fails, seen_x);
    foreach (seen_a[i]) $display("  a[%0d]=%b", i, seen_a[i]);
  end
endmodule
