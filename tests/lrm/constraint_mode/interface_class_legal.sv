// The legal counterpart of interface_classes/illegal_constraint_mode: the call uses the handle of class A.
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
    a.constraint_mode(0);
    ok = h.randomize();
    $display("%0d %0d", ok, a.c.constraint_mode());
    $finish;
  end
endmodule
