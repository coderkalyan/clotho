// A fork child calls constraint_mode(0) with no block: every block of the object is turned off
// (LRM 18.9), so the object's randomize() that follows has no constraint against it. Both blocks
// are on before the call, and they contradict each other.
class A;
  rand bit [7:0] x;
  constraint c { x == 1; }
  constraint d { x == 2; }
  task t;
    fork
      constraint_mode(0);
    join
  endtask
endclass

module top;
  A a;
  int r;
  initial begin
    a = new;
    a.t();
    r = a.randomize();
    $display("%0d", r);
    $finish;
  end
endmodule
