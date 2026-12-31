// 11.4.14.1, 25.9: an object is streamed through a virtual interface, also one of a class that the interface declares.
interface Bus;
  class Base;
    byte a = 4;
  endclass
  class Derived extends Base;
    byte b = 5;
  endclass
  Base h;
  initial begin
    static Derived d = new;
    h = d;
  end
endinterface
module top;
  Bus one(), two();
  virtual Bus v;
  byte q [$];
  initial begin
    #1;
    v = two;
    {>>{v.h}} = 16'h0109;
    q = {>>{v.h}};
    $display("%p %0d", q, $countones(v.h));
    v = one;
    q = {>>{v.h}};
    $display("%p %0d", q, $countones(v.h));
  end
endmodule
