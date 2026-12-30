// A fork child turns off the block `c` by its bare name (LRM 18.9). The child reads `this`, so
// the call acts on the object the task was called on; the block is off at #6.
class A;
  rand bit [7:0] x;
  constraint c { x == 1; }
  task off_later;
    fork
      begin #5; c.constraint_mode(0); end
    join_none
  endtask
endclass

module top;
  A a;
  initial begin
    a = new;
    a.off_later();
    #6 $display("%0d", a.c.constraint_mode());
    $finish;
  end
endmodule
