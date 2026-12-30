// A::s refers to the static block and needs no object (8.23). The call sets the
// one mode of s, for the existing object a and for b, which is created later.
class A;
  rand int x;
  static constraint s { x == 3; }
endclass

module top;
  A a, b;
  initial begin
    a = new;
    A::s.constraint_mode(0);
    b = new;
    $display("%0d %0d", a.s.constraint_mode(), b.s.constraint_mode());
    $finish;
  end
endmodule
