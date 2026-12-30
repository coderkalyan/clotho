// The class of the calling method has no block s. `A::s` still names the static block of A (LRM
// 8.23, 18.5.10), which is turned off.
class A; rand int x; static constraint s { x == 1; } endclass
class B;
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
    $display("%0d", a.s.constraint_mode());
    $finish;
  end
endmodule
