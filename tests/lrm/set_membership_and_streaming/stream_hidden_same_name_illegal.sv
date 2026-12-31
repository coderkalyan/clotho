// 8.14, 11.4.14.1: a derived class that declares a property of the same name does not replace the one of its base class,
// so a local one is still a member of the object.
class Base;
  local byte a = 1;
endclass
class Derived extends Base;
  byte a = 2;
endclass
module top;
  Derived d = new;
  byte q [$];
  initial begin
    q = {>>{d}};
  end
endmodule
