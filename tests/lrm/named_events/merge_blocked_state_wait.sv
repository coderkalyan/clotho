// 15.5.5.1 (ruling): assigning an event variable does not release a process
// blocked in a wait on its triggered state, even if the event assigned is
// already triggered. The process goes on waiting for the object the variable
// referred to when the wait began.
module t;
   event e, e2;
   event old = e;
   initial wait (e.triggered) $display("woke at %0d", $time);
   initial begin
      #1 -> e2;
      e = e2;
      #1 -> e;
      #1 -> old;
   end
endmodule
