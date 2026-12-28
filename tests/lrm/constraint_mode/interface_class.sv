interface class Item;
endclass

class A implements Item;
  rand int x;
  constraint c { x == 3; }
endclass

module top;
  A a;
  Item h;
  int ok;
  initial begin
    a = new;
    h = a;
    h.constraint_mode(0);
    ok = h.randomize();
    $display("%0d %0d", ok, a.c.constraint_mode());
    $finish;
  end
endmodule
