// 8.16: a superclass variable shall not be assigned directly to a subclass variable,
// even if it holds an object of the subclass.
module t;
  class Base;
  endclass

  class Derived extends Base;
  endclass

  initial begin
    Base b;
    Derived made;
    Derived d;
    made = new;
    b = made;
    d = b;
  end
endmodule
