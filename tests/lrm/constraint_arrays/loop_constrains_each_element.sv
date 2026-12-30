// The loop constrains every element, each with its own index: a[i] is 0 to i.
module top;
  class C;
    rand bit [1:0] a[4];
    constraint c { foreach (a[i]) a[i] <= i; }
  endclass

  C c;
  bit [3:0] seen[4];
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      foreach (seen[i]) seen[i][c.a[i]] = 1;
    end
    $display("fails=%0d", fails);
    foreach (seen[i]) $display("a[%0d] seen=%b", i, seen[i]);
  end
endmodule
