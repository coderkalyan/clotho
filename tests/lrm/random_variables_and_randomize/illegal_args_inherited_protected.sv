// An inherited protected property is not accessible outside the class (8.18).
class Base;
  protected rand int guarded;
endclass

class Derived extends Base;
endclass

module top;
  Derived p = new;
  int ok;

  initial begin
    ok = p.randomize(guarded);
  end
endmodule
