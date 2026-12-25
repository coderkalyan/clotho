// 8.21: an abstract class may extend another and implement some of its pure virtual
// methods; a class that implements the rest is complete, and so are its subclasses.
module t;
  virtual class A;
    pure virtual function string f();
    pure virtual function string g();
  endclass

  virtual class B extends A;
    virtual function string f(); return "B.f"; endfunction
  endclass

  class C extends B; virtual function string g(); return "C.g"; endfunction endclass

  class D extends C;
  endclass

  initial begin
    A a;
    C c;
    D d;
    c = new;
    a = c;
    $display("C object: %s %s", a.f(), a.g());
    d = new;
    a = d;
    $display("D object: %s %s", a.f(), a.g());
  end
endmodule
