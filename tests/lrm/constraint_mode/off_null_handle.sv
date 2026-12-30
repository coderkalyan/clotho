// Evaluating block c would read through the null handle h. It is off, so
// randomize() does not consider it.
class Limit;
  int n = 3;
endclass

class A;
  rand int x;
  Limit h = null;
  constraint c { x < h.n; }
  constraint d { x == 4; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    a.c.constraint_mode(0);
    ok = a.randomize();
    $display("ok=%0d x=%0d", ok, a.x);
    $finish;
  end
endmodule
