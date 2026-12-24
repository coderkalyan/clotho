// 11.4.14.1: a handle streams the object's members, base class first, following nested handles.
module top;
  class Inner;
    byte i;
  endclass
  class Base;
    byte a;
    byte b;
  endclass
  class Derived extends Base;
    byte c;
    Inner h;
    byte d;
  endclass
  Derived p;
  Base base_handle;
  logic [39:0] r;
  byte q [$];
  initial begin
    p = new;
    p.h = new;
    p.a = 8'h11;
    p.b = 8'h22;
    p.c = 8'h33;
    p.h.i = 8'h44;
    p.d = 8'h55;
    r = {>>{p}};
    $display("%h", r);
    // Ruling on 11.4.14.1: a base-class handle streams the whole object it refers to.
    base_handle = p;
    q = {>>{base_handle}};
    $display("through a base handle %0d", q.size());
    foreach (q[i]) $display("  %h", q[i]);
  end
endmodule
