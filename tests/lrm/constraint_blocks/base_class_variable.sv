// Loops in a base and a derived class constrain the variable of the base class.
module top;
  class Base;
    rand bit [2:0] x;
    int q[$] = {1, 2};
    constraint b { foreach (q[i]) x != q[i] + 2; }
  endclass

  class Derived extends Base;
    int r[$] = {5};
    constraint d {
      foreach (q[i]) x != q[i];
      foreach (r[i]) x != r[i];
    }
  endclass

  Base c;
  Derived d;
  bit [7:0] seen;
  int fails;

  initial begin
    d = new;
    c = d;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
