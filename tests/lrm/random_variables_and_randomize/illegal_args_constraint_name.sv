// The arguments name properties of the object (18.11). A constraint block that it
// inherits is not one.
class Base;
  rand int x;
  constraint positive { x > 0; }
endclass

class Derived extends Base;
  function int f();
    return randomize(positive);
  endfunction
endclass

module top;
  Derived d = new;
  int ok;

  initial begin
    ok = d.f();
  end
endmodule
