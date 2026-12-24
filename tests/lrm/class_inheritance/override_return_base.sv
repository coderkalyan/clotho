// 8.20: the return class of an override may be derived from the prototype's, not be a
// base class of it.
module t;
  class Item;
    int v = 1;
  endclass

  class SubItem extends Item;
  endclass

  class Base;
    virtual function SubItem make(); return null; endfunction
  endclass

  class Derived extends Base;
    virtual function Item make(); SubItem s = new; return s; endfunction
  endclass
endmodule
