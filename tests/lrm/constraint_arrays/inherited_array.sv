// The derived class constrains the inherited array: it keeps the loop "low",
// replaces the loop "fixed" and adds the loop "order". The call is made through
// a handle of the base class. "low" and "order" allow {2, 1, 0}, {3, 1, 0},
// {3, 2, 0} and {3, 2, 1}; the new "fixed" removes the first two.
module top;
  class Base;
    rand bit [2:0] a[3];
    constraint low { foreach (a[i]) a[i] < 4; }
    constraint fixed { foreach (a[i]) a[i] == 7; }
  endclass

  class Derived extends Base;
    constraint fixed { a[1] != 1; }
    constraint order { foreach (a[i]) i > 0 -> a[i] < a[i - 1]; }
  endclass

  Base b;
  Derived d;
  bit [7:0] seen[3];
  int fails;

  initial begin
    d = new;
    b = d;
    repeat (400) begin
      if (b.randomize() != 1) fails++;
      foreach (seen[i]) seen[i][b.a[i]] = 1;
    end
    $display("fails=%0d", fails);
    foreach (seen[i]) $display("a[%0d] seen=%b", i, seen[i]);
  end
endmodule
