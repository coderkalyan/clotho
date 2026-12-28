// The unnamed call turns off both blocks of a. Block s is static, so it is then
// off for b too, while c stays on for b.
class A;
  rand int x, y;
  static constraint s { x == 1; }
  constraint c { y == 2; }
endclass

module top;
  A a, b;
  initial begin
    a = new;
    b = new;
    a.constraint_mode(0);
    $display("a: %0d %0d", a.s.constraint_mode(), a.c.constraint_mode());
    $display("b: %0d %0d", b.s.constraint_mode(), b.c.constraint_mode());
    $finish;
  end
endmodule
