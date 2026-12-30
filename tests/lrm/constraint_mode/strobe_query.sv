// $strobe prints its arguments at the end of the time step (LRM 21.2.2), so a query of a constraint
// block's mode reads the mode as the step leaves it (LRM 18.9).
class A;
  rand bit [3:0] x;
  constraint c { x == 1; }
endclass

module top;
  A a;
  initial begin
    a = new;
    $strobe("%0d", a.c.constraint_mode());
    a.c.constraint_mode(0);
    #1 $finish;
  end
endmodule
