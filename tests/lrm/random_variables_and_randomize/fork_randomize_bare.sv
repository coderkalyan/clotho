// A fork child calls randomize() with no receiver: it randomizes the object of the task (LRM 18.4).
// The one block on is x == 1, so the object's x is 1 after the fork joins.
class A;
  rand bit [7:0] x;
  constraint c { x == 1; }
  task t;
    fork
      void'(randomize());
    join
  endtask
endclass

module top;
  A a;
  initial begin
    a = new;
    a.t();
    $display("%0d", a.x);
    $finish;
  end
endmodule
