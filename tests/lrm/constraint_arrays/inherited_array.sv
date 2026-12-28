// The derived class constrains the inherited array: it keeps the loop "low",
// replaces the loop "fixed" and adds the loop "order". The call is made through
// a handle of the base class. Three descending values below 3 are 2, 1 and 0.
module top;
  class Base;
    rand bit [2:0] a[3];
    constraint low { foreach (a[i]) a[i] < 3; }
    constraint fixed { foreach (a[i]) a[i] == 7; }
  endclass

  class Derived extends Base;
    constraint fixed { a[1] != 0; }
    constraint order { foreach (a[i]) i > 0 -> a[i] < a[i - 1]; }
  endclass

  Base b;
  Derived d;
  int fails, wrong;

  initial begin
    d = new;
    b = d;
    repeat (20) begin
      if (b.randomize() != 1) fails++;
      foreach (b.a[i]) if (b.a[i] != 2 - i) wrong++;
    end
    $display("fails=%0d wrong=%0d", fails, wrong);
  end
endmodule
