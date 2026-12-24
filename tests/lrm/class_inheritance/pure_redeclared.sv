// 8.21: an abstract class may extend a complete one and override an implemented
// method by a pure virtual one, which a later class implements again.
module t;
  class A;
    virtual function string f(); return "A"; endfunction
  endclass

  virtual class B extends A;
    pure virtual function string f();
  endclass

  class C extends B; virtual function string f(); return "C"; endfunction endclass

  initial begin
    A a;
    C c;
    a = new;
    $display("A object: %s", a.f());
    c = new;
    a = c;
    $display("C object: %s", a.f());
  end
endmodule
