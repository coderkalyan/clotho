// Derived replaces c, and Further extends Derived without replacing it. In Further, super.c names Derived's block,
// which the object has, so the call is legal and turns that block off (LRM 8.15, 18.5.2).
class Base;
  rand int x;
  constraint c { x == 1; }
endclass

class Derived extends Base;
  constraint c { x == 2; }
endclass

class Further extends Derived;
  function void super_off();
    super.c.constraint_mode(0);
  endfunction
endclass

module top;
  Further a;
  int ok;
  initial begin
    a = new;
    a.super_off();
    $display("%0d", a.c.constraint_mode());
    ok = a.randomize();
    $display("ok=%0d", ok);
    $finish;
  end
endmodule
