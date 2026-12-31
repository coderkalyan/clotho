// The arguments name properties of the class of the handle (18.11). A property that
// only a derived class declares is not one of them.
class Base;
  rand int x;
endclass

class Derived extends Base;
  rand int y;
endclass

module top;
  Derived d = new;
  Base b = d;
  int ok;

  initial begin
    ok = b.randomize(y);
  end
endmodule
