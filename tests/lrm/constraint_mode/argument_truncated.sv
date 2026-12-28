// The argument has type bit, so 2 is truncated to 0 (off) and 3 to 1 (on).
class A;
  rand int x;
  constraint c { x == 3; }
endclass

module top;
  A a;
  int v;
  initial begin
    a = new;
    v = 2;
    a.c.constraint_mode(v);
    $display("%0d", a.c.constraint_mode());
    v = 3;
    a.c.constraint_mode(v);
    $display("%0d", a.c.constraint_mode());
    $finish;
  end
endmodule
