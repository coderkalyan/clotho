// Derived does not replace c, so super.c in its method names the base's c. The object is of Further,
// which replaces c: the object's block under that name is Further's, so the call acts on it (18.5.2).
// Block e contradicts Further's c, so randomize() succeeds only once c is off.
class Base;
  rand int x;
  constraint c { x == 1; }
endclass

class Derived extends Base;
  function void super_off();
    super.c.constraint_mode(0);
  endfunction
endclass

class Further extends Derived;
  constraint c { x == 2; }
  constraint e { x != 2; }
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
