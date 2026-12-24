// 8.16 cases 3 and 1: $cast succeeds for the literal null, and for a null handle
// whose class is derived from the destination's.
module t;
  class Base;
  endclass

  class Derived extends Base;
  endclass

  initial begin
    Base b;
    Derived d;
    Derived none;
    int ok;

    d = new;
    ok = $cast(d, null);
    $display("literal: %0d null %0d", ok, d == null);

    b = new;
    none = null;
    ok = $cast(b, none);
    $display("upcast: %0d null %0d", ok, b == null);
  end
endmodule
