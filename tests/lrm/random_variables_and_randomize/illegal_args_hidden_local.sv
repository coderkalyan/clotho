// The arguments name properties of the object (18.11). In Derived, x is the local
// property, which hides the one of Base (8.14) and which a method of Base cannot
// access (8.18).
typedef class Derived;

class Base;
  rand int x;
  function int f(Derived d);
    return d.randomize(x);
  endfunction
endclass

class Derived extends Base;
  local rand int x;
endclass

module top;
  Derived d = new;
  Base b = new;
  int ok;

  initial begin
    ok = b.f(d);
  end
endmodule
