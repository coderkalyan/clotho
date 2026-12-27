// ERROR && FALSE is FALSE, also when the error is in the left operand.
// Only iterations 0 and 3 give a constraint.
module top;
  class Item;
    bit en;
    function new(bit en);
      this.en = en;
    endfunction
  endclass

  class C;
    rand bit [2:0] x;
    Item h[4];
    constraint c { foreach (h[i]) (h[i].en && h[i] != null) -> x != i; }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    c.h[0] = new(1);
    c.h[2] = new(0);
    c.h[3] = new(1);
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
