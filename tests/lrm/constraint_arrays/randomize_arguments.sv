// An array that is missing from the argument list is state for that call: it
// keeps its values, and the loop uses those.
module top;
  class C;
    rand bit [1:0] a[3], b[3];
    constraint c { foreach (a[i]) b[i] > a[i]; }
  endclass

  C c;
  bit [3:0] seen_a[3], seen_b[3];
  int fails;

  initial begin
    c = new;

    c.a = '{0, 1, 2};
    repeat (400) begin
      if (c.randomize(b) != 1) fails++;
      foreach (seen_a[i]) seen_a[i][c.a[i]] = 1;
      foreach (seen_b[i]) seen_b[i][c.b[i]] = 1;
    end
    $display("randomize(b): fails=%0d", fails);
    foreach (seen_a[i]) $display("  %0d: a=%b b=%b", i, seen_a[i], seen_b[i]);

    fails = 0;
    foreach (seen_a[i]) seen_a[i] = 0;
    foreach (seen_b[i]) seen_b[i] = 0;
    c.b = '{1, 2, 3};
    repeat (400) begin
      if (c.randomize(a) != 1) fails++;
      foreach (seen_a[i]) seen_a[i][c.a[i]] = 1;
      foreach (seen_b[i]) seen_b[i][c.b[i]] = 1;
    end
    $display("randomize(a): fails=%0d", fails);
    foreach (seen_a[i]) $display("  %0d: a=%b b=%b", i, seen_a[i], seen_b[i]);
  end
endmodule
