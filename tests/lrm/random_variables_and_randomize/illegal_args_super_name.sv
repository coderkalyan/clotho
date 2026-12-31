// An argument is the name of a property, an identifier (18.11, Syntax 18-10), also
// where the property is inherited.
class Base;
  rand int x;
  constraint positive { x > 0; }
endclass

class Derived extends Base;
  function int f();
    return randomize(super.x);
  endfunction
endclass

module top;
  Derived d = new;
  int ok;

  initial begin
    ok = d.f();
  end
endmodule
