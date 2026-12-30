// An inactive variable is a state variable, so m = 0 is a false guard that
// removes the constraint and the error of the null element.
module top;
  class Item;
    int v;
    function new(int v);
      this.v = v;
    endfunction
  endclass

  class C;
    rand bit m;
    rand bit [2:0] x;
    Item h[2];
    constraint c { foreach (h[i]) m -> x != h[i].v; }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    c.h[0] = new(2);
    c.m.rand_mode(0);
    c.m = 0;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d m=%0d seen=%b", fails, c.m, seen);
  end
endmodule
