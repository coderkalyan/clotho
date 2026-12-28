// Neither block can be satisfied, so randomize() succeeds only if both are off.
class A;
  rand int x, y;
  constraint c1 { x == 1; x == 2; }
  constraint c2 { y == 3; y == 4; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    a.constraint_mode(0);
    $display("%0d %0d", a.c1.constraint_mode(), a.c2.constraint_mode());
    ok = a.randomize();
    $display("off: ok=%0d", ok);
    a.constraint_mode(1);
    $display("%0d %0d", a.c1.constraint_mode(), a.c2.constraint_mode());
    ok = a.randomize();
    $display("on: ok=%0d", ok);
    $finish;
  end
endmodule
