// A prototype with no external block is an empty constraint (LRM 18.5.1). It has a mode of its
// own, and turning it off leaves the other blocks as they are (LRM 18.9).
class A;
  rand int x;
  constraint e;
  constraint c { x == 3; }
endclass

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
