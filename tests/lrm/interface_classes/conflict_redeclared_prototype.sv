interface class A;
  pure virtual function string f();
endclass

interface class B;
  pure virtual function string f();
endclass

interface class J extends A, B;
  pure virtual function string f();
endclass

class C implements J;
  virtual function string f();
    return "C";
  endfunction
endclass

module top;
  C c;
  A a;
  B b;
  J j;
  initial begin
    c = new;
    a = c;
    b = c;
    j = c;
    $display("through A: %s", a.f());
    $display("through B: %s", b.f());
    $display("through J: %s", j.f());
  end
endmodule
