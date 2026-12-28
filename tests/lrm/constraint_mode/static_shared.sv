// Blocks s and e contradict each other, so randomizing b succeeds only if the call
// on a turned s off for b too.
class A;
  rand int x;
  static constraint s { x == 3; }
  constraint e { x == 5; }
endclass

module top;
  A a, b;
  int ok;
  initial begin
    a = new;
    b = new;
    a.s.constraint_mode(0);
    $display("%0d %0d", a.s.constraint_mode(), b.s.constraint_mode());
    ok = b.randomize();
    $display("ok=%0d x=%0d", ok, b.x);
    b.s.constraint_mode(1);
    $display("%0d %0d", a.s.constraint_mode(), b.s.constraint_mode());
    $finish;
  end
endmodule
