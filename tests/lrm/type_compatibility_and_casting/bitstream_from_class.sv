// A cast of a class handle converts the members of the object, those of the base class first.
module top;
  class One;
    int x = 42;
  endclass
  class Base;
    byte a = 1;
  endclass
  class Derived extends Base;
    byte b = 2;
  endclass
  One o;
  Derived d;
  initial begin
    o = new;
    $display("single %0d", int'(o));
    d = new;
    $display("inherited %h", shortint'(d));
  end
endmodule
