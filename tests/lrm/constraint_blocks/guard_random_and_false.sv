// RANDOM && FALSE is FALSE, so null elements give no constraint and no error.
// The other element makes {m, x} = {1, 2} illegal.
module top;
  class Item;
    int v;
    function new(int v);
      this.v = v;
    endfunction
  endclass

  class C;
    rand bit m;
    rand bit [1:0] x;
    Item h[3];
    constraint c { foreach (h[i]) (m && h[i] != null) -> x != h[i].v; }
  endclass

  C c;
  bit [7:0] seen;  // indexed by {m, x}
  int fails;

  initial begin
    c = new;
    c.h[1] = new(2);
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[{c.m, c.x}] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
