// 15.5.3: wait on triggered unblocks whether the wait executes before the
// trigger or after it in the same time step.
module t;
   event e;
   initial wait (e.triggered) $display("early waiter at %0d", $time);
   initial begin
      #3 -> e;
      #0 wait (e.triggered) $display("late waiter at %0d", $time);
   end
endmodule
