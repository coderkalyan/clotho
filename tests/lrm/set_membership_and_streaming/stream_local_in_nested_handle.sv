// 11.4.14.1: the access rule looks at the class of the handle that is streamed, here a member of another object.
module top;
  class Inner;
    local byte x;
  endclass
  class Outer;
    byte a;
    Inner h;
  endclass
  Outer o;
  byte q [$];
  initial begin
    o = new;
    o.h = new;
    q = {>>{o.h}};
  end
endmodule
