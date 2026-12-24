interface class I;
  pure virtual function string f();
endclass

interface class A extends I;
  pure virtual function string f();
endclass

interface class B extends I;
endclass

interface class J extends A, B;
  pure virtual function string f();
endclass

class C implements J;
  virtual function string f();
    return "C";
  endfunction
endclass

class D implements A, B;
  virtual function string f();
    return "D";
  endfunction
endclass

module top;
  C c;
  D d;
  A a;
  B b;
  initial begin
    c = new;
    d = new;
    a = c;
    b = c;
    $display("resolved in J: %s %s", a.f(), b.f());
    a = d;
    b = d;
    $display("resolved in a class: %s %s", a.f(), b.f());
  end
endmodule
