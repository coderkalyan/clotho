interface class I;
  parameter int SIZE = 64;
  typedef shortint T;
  pure virtual function string f();
endclass

interface class A extends I;
endclass

interface class B extends I;
endclass

interface class J extends A, B;
endclass

class C implements J;
  virtual function string f();
    return "C";
  endfunction
endclass

module top;
  C c;
  J j;
  A a;
  B b;
  I i;
  initial begin
    c = new;
    j = c;
    a = j;
    b = j;
    $display("J parameter and type: %0d %0d", J::SIZE, $bits(J::T));
    $display("J: %s", j.f());
    $display("A: %s", a.f());
    $display("B: %s", b.f());
    i = a;
    $display("I from A: %s", i.f());
    i = b;
    $display("I from B: %s", i.f());
  end
endmodule
