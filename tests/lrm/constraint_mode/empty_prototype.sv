// A prototype completed by an external block has a mode of its own (LRM 18.5.1), and the
// external block of `e` is in force until it is turned off. The external block gives e the
// constraint x < 2, which is not considered once e is off.
class A;
  rand int x;
  extern constraint e;
  constraint c { x == 3; }
endclass

constraint A::e { x < 2; }

module top;
  A a;
  int ok;
  initial begin
    a = new;
    $display("%0d %0d", a.e.constraint_mode(), a.c.constraint_mode());
    a.e.constraint_mode(0);
    $display("%0d %0d", a.e.constraint_mode(), a.c.constraint_mode());
    ok = a.randomize();
    $display("ok=%0d x=%0d", ok, a.x);
    $finish;
  end
endmodule
