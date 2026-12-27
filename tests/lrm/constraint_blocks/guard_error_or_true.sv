// ERROR || TRUE is TRUE, also when the error is in the left operand.
// Iterations 0 (v is 3) and 1 (null) give a constraint.
module top;
  class Item;
    int v;
    function new(int v);
      this.v = v;
    endfunction
  endclass

  class C;
    rand bit [2:0] x;
    Item h[3];
    constraint c { foreach (h[i]) (h[i].v == 3 || h[i] == null) -> x != i; }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    c.h[0] = new(3);
    c.h[2] = new(4);
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
