// FALSE && ERROR is FALSE, so the guard of a loop without iterations gives no
// error.
module top;
  class Item;
    int v;
  endclass

  class C;
    rand bit [2:0] x;
    Item h;
    int q[$];
    constraint c { (h != null && h.v == 1) -> foreach (q[i]) x != q[i]; }
  endclass

  C c;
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
