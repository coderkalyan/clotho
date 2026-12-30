// A pure constraint is a prototype that the derived class completes (LRM 18.5.2). Its mode is
// reached through the base handle, and it is the same block as the one the derived object has: after
// `c` is turned off through `b`, it is off through `d` too (LRM 18.9). `e` stays on.
virtual class B;
  rand bit [7:0] x;
  pure constraint c;
endclass

class D extends B;
  constraint c { x == 1; }
  constraint e { x == 5; }
endclass

module top;
  B b;
  D d;
  int ok;
  initial begin
    d = new;
    b = d;
    b.c.constraint_mode(0);
    ok = d.randomize();
    $display("%0d %0d %0d", b.c.constraint_mode(), d.c.constraint_mode(), ok);
    $display("%0d", d.x);
    $finish;
  end
endmodule
