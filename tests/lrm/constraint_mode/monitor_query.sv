// $monitor prints when the value of an argument changes (LRM 21.2.3). The argument is a query of a
// constraint block's mode, so the change that a `constraint_mode(0)` call makes is printed (LRM 18.9).
class A;
  rand bit [3:0] x;
  constraint c { x == 1; }
endclass

module top;
  A a;
  initial begin
    a = new;
    $monitor("mon %0d", a.c.constraint_mode());
    #1 a.c.constraint_mode(0);
    #1 $finish;
  end
endmodule
