// A query may be discarded by a void cast, and a real argument is assigned to the bit formal of
// constraint_mode (LRM 18.9, 13.4.1). Blocks c and d contradict each other, so randomize() succeeds
// exactly when c is off.
class A;
  rand bit [3:0] x;
  constraint c { x == 1; }
  constraint d { x == 2; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    a.c.constraint_mode(0.0);
    ok = a.randomize();
    $display("%0d", ok);
    a.c.constraint_mode(1.0);
    ok = a.randomize();
    $display("%0d", ok);
    void'(a.c.constraint_mode());
    ok = a.c.constraint_mode();
    $display("%0d", ok);
    $finish;
  end
endmodule
