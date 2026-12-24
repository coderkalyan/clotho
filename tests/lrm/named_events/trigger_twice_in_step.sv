// 15.5.1: every trigger unblocks the waiters, also when the event has already
// been triggered in the same time step. The #0 lets the waiter wait again.
module t;
   event e;
   initial repeat (3) begin
      @e;
      $display("woke at %0d", $time);
   end
   initial begin
      #1 -> e;
      #0 -> e;
      #4 -> e;
   end
endmodule
