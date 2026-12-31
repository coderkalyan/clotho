// Ruling on 6.24.3 and 11.4.14.1: a cast and $bits take the members of the declared class, also of a handle inside the
// object. A stream takes the whole object.
module top;
  class Base;
    byte a = 1;
  endclass
  class Derived extends Base;
    byte b = 2;
  endclass
  class Outer;
    byte x = 7;
    Base h;
  endclass
  Derived d = new;
  Outer o = new;
  byte q [$];
  initial begin
    o.h = d;
    q = {>>{o}};
    $display("%h %0d %p", shortint'(o), $bits(o), q);
  end
endmodule
