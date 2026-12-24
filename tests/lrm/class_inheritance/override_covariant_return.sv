// 8.20: an override may return a class derived from the prototype's return class; a
// call through the subclass has that type.
module t;
  class Item;
    int v = 1;
  endclass

  class SubItem extends Item;
    int extra = 30;
  endclass

  class Base;
    virtual function Item make();
      Item i = new;
      return i;
    endfunction
  endclass

  class Derived extends Base;
    virtual function SubItem make();
      SubItem s = new;
      s.v = 2;
      return s;
    endfunction
  endclass

  initial begin
    Base b;
    Derived d;
    Item i;
    SubItem s;
    d = new;
    b = d;
    i = b.make();
    $display("through base %0d", i.v);
    s = d.make();
    $display("through derived %0d %0d", s.v, s.extra);
  end
endmodule
