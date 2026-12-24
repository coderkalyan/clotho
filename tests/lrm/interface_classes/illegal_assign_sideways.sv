interface class A;
endclass

interface class B;
endclass

class C implements A, B;
endclass

module top;
  C c;
  A a;
  B b;
  initial begin
    c = new;
    a = c;
    b = a;
  end
endmodule
