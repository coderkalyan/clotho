// A false outer guard also removes an inner guard that would be an error.
module top;
  class Item;
    bit en;
    int v;
    function new(bit en, int v);
      this.en = en;
      this.v = v;
    endfunction
  endclass

  class C;
    rand bit [2:0] x;
    Item h[3];
    constraint c {
      foreach (h[i])
        if (h[i] != null) {
          if (h[i].en) x != h[i].v;
        }
    }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    c.h[1] = new(1, 2);
    c.h[2] = new(0, 5);
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
