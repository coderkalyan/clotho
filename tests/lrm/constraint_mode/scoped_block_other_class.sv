// `A::s` names the static block of class A (LRM 8.23, 18.5.10). The call is made in a method of
// B, which has its own non-static block s. Only A's block is turned off; B's stays on.
class A; rand int x; static constraint s { x == 1; } endclass
class B;
  rand int y;
  constraint s { y == 2; }
  function void off();
    A::s.constraint_mode(0);
  endfunction
endclass

module top;
  A a;
  B b;
  initial begin
    a = new;
    b = new;
    b.off();
    $display("%0d %0d", a.s.constraint_mode(), b.s.constraint_mode());
    $finish;
  end
endmodule
