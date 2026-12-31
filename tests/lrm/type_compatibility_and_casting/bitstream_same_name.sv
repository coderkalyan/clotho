// 8.14, 6.24.3: an object has the properties of its base class, also one whose name the derived class declares again.
module top;
  class Base;
    byte a = 1;
  endclass
  class Derived extends Base;
    byte a = 2;
  endclass
  Derived d = new;
  initial begin
    $display("%h %0d %0d", shortint'(d), $bits(d), $countones(d));
  end
endmodule
