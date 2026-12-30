// Blocks c1 and e contradict each other, so randomizing the copy succeeds only if
// c1 is off there too.
class A;
  rand int x, y;
  constraint c1 { x == 1; }
  constraint c2 { y == 2; }
  constraint e { x == 5; }
endclass

module top;
  A a, b;
  int ok;
  initial begin
    a = new;
    a.c1.constraint_mode(0);
    b = new a;
    $display("%0d %0d", b.c1.constraint_mode(), b.c2.constraint_mode());
    ok = b.randomize();
    $display("ok=%0d x=%0d y=%0d", ok, b.x, b.y);
    // A change in the copy leaves the source alone.
    b.c2.constraint_mode(0);
    $display("%0d %0d", a.c2.constraint_mode(), b.c2.constraint_mode());
    $finish;
  end
endmodule
