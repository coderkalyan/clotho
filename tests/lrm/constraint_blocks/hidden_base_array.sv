// Both loops iterate over Base::q (1, 2), not the q that hides it.
module top;
  class Base;
    rand bit [2:0] x;
    int q[$] = {1, 2};
    constraint b { foreach (q[i]) x != q[i]; }
  endclass

  class Derived extends Base;
    int q[$] = {5, 6, 7};
    constraint d { foreach (super.q[i]) x != super.q[i] + 2; }
  endclass

  Derived c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
