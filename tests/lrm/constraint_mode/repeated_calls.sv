// Each call sets the state, so only the last call counts.
class A;
  rand int x;
  constraint c { x == 3; }
endclass

module top;
  A a;
  initial begin
    a = new;
    a.c.constraint_mode(0);
    a.c.constraint_mode(0);
    $display("%0d", a.c.constraint_mode());
    a.c.constraint_mode(1);
    $display("%0d", a.c.constraint_mode());
    a.c.constraint_mode(1);
    a.c.constraint_mode(0);
    $display("%0d", a.c.constraint_mode());
    $finish;
  end
endmodule
