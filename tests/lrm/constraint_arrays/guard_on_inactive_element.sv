// An element of an inactive array is a state variable, so a[1] = 0 is a false
// guard that removes the constraint on b[2], which does not exist.
module top;
  class C;
    rand bit a[2];
    rand bit [1:0] b[2];
    constraint c { foreach (a[i]) a[i] -> b[i + 1] == 3; }
  endclass

  C c;
  bit [3:0] seen[2];
  int fails;

  initial begin
    c = new;
    c.a.rand_mode(0);
    c.a = '{1, 0};
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      foreach (seen[i]) seen[i][c.b[i]] = 1;
    end
    $display("fails=%0d a=%0d %0d", fails, c.a[0], c.a[1]);
    foreach (seen[i]) $display("b[%0d] seen=%b", i, seen[i]);
  end
endmodule
