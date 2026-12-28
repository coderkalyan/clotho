// A and D both declare a static block s. `A::s` in a static method of D, and in an instance method
// of D, names A's block (LRM 8.23, 18.5.10), and leaves D's block s on. The block of D is in force
// for a D object, so its randomize() draws x == 2.
class A; rand bit [3:0] x; static constraint s { x == 1; } endclass
class D extends A;
  static constraint s { x == 2; }
  static function void soff();
    A::s.constraint_mode(0);
  endfunction
  function void off();
    A::s.constraint_mode(0);
  endfunction
endclass

module top;
  A a;
  D d;
  int r;
  initial begin
    a = new;
    d = new;
    D::soff();
    $display("%0d %0d", a.s.constraint_mode(), d.s.constraint_mode());
    a.s.constraint_mode(1);
    d.off();
    $display("%0d %0d", a.s.constraint_mode(), d.s.constraint_mode());
    r = d.randomize();
    $display("%0d %0d", r, d.x);
    $finish;
  end
endmodule
