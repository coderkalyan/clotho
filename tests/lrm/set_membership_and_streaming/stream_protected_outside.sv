// 11.4.14.1: a handle shall not be streamed where the object's protected members are inaccessible.
module top;
  class C;
    protected byte a;
    byte b;
  endclass
  C c;
  byte q [$];
  initial begin
    c = new;
    q = {>>{c}};
  end
endmodule
