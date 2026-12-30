// Only a[2] is constrained. The elements that no constraint refers to are still
// randomized.
module top;
  class C;
    rand bit [1:0] a[4];
    constraint c { a[2] == 1; }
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
