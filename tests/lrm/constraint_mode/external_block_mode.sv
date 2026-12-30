// A prototype completed by an external block has a mode of its own (LRM 18.5.1). While `e` is on,
// its x < 2 contradicts c, so randomize() fails and x keeps its value. Once `e` is off, randomize()
// succeeds with x == 3.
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
    ok = a.randomize();
    $display("ok=%0d", ok);
    a.e.constraint_mode(0);
    ok = a.randomize();
    $display("ok=%0d x=%0d", ok, a.x);
    $finish;
  end
endmodule
