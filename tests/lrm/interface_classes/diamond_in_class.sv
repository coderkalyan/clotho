interface class I;
  pure virtual function string f();
endclass

interface class A extends I;
  pure virtual function string fa();
endclass

interface class B extends I;
  pure virtual function string fb();
endclass

class Base implements I;
  virtual function string f();
    return "Base.f";
  endfunction
endclass

class C extends Base implements A, B;
  virtual function string fa();
    return "C.fa";
  endfunction
  virtual function string fb();
    return "C.fb";
  endfunction
endclass

module top;
  C c;
  I i;
  A a;
  B b;
  initial begin
    c = new;
    i = c;
    a = c;
    b = c;
    $display("I: %s", i.f());
    $display("A: %s %s", a.f(), a.fa());
    $display("B: %s %s", b.f(), b.fb());
  end
endmodule
