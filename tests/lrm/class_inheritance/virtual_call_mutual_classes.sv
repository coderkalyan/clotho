// 8.20, 8.27: a class that Base refers to calls a virtual method of Base. The argument
// is a superclass handle, to which a subclass handle may be passed (8.16).
module t;
  typedef class Helper;

  class Base;
    Helper h;
    virtual function int tag();
      return 1;
    endfunction
    function int via();
      return h.ask(this);
    endfunction
  endclass

  class Helper;
    function int ask(Base b);
      return b.tag();
    endfunction
  endclass

  class Derived extends Base;
    virtual function int tag();
      return 2;
    endfunction
  endclass

  initial begin
    Helper h;
    Base b;
    Derived d;
    h = new;
    b = new;
    d = new;
    b.h = h;
    d.h = h;
    $display("base object %0d", b.via());
    $display("derived object %0d", d.via());
    $display("derived argument %0d", h.ask(d));
  end
endmodule
