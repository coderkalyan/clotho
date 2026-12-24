// 8.20, 13.5.3: an override may give an argument another default value. The compiler
// inserts the default, so a call through a base class handle gets the base's, whatever
// method the object then selects.
module t;
  class Base;
    virtual function int f(int a = 1);
      return a;
    endfunction
  endclass

  class Derived extends Base;
    virtual function int f(int a = 2);
      return a * 10;
    endfunction
  endclass

  initial begin
    Base b;
    Derived d;
    b = new;
    d = new;
    $display("base %0d", b.f());
    $display("derived %0d", d.f());
    b = d;
    $display("derived through base %0d", b.f());
  end
endmodule
