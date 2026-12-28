// D replaces the static block s of A (LRM 18.5.2). Through an A handle, `a.s` is the block the
// object has under that name, D's, as for a virtual method (LRM 18.5.2, 18.9); A::s is not changed.
// With D::s off, a D object has only na and nd, which hold for x = 0. An A object has s and na,
// which contradict each other.
class A; rand int x; static constraint s { x == 1; } constraint na { x != 1; } endclass
class D extends A; static constraint s { x == 2; } constraint nd { x != 2; } endclass

module top;
  A base;
  D d1;
  D d2;
  A a;
  int ok;
  initial begin
    base = new;
    d1 = new;
    d2 = new;
    a = d1;
    a.s.constraint_mode(0);
    $display("%0d %0d %0d", base.s.constraint_mode(), d2.s.constraint_mode(), a.s.constraint_mode());
    ok = base.randomize();
    $display("%0d", ok);
    ok = d2.randomize();
    $display("%0d", ok);
    $finish;
  end
endmodule
