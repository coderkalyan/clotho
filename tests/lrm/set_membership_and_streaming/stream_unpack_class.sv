// 11.4.14.3: unpacking into a handle writes the existing object's members and creates no object.
module top;
  class Base;
    byte a;
  endclass
  class Derived extends Base;
    shortint b;
  endclass
  Derived p, alias_of_p;
  Base base_handle;
  initial begin
    p = new;
    alias_of_p = p;
    {>>{p}} = 24'h112233;
    $display("members %h %h", alias_of_p.a, alias_of_p.b);
    $display("same object %b", p == alias_of_p);
    // Ruling on 11.4.14.1: through a base-class handle too, the whole object is written.
    base_handle = p;
    {>>{base_handle}} = 24'h445566;
    $display("through a base handle %h %h", p.a, p.b);
  end
endmodule
