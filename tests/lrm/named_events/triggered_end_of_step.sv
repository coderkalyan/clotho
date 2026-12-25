// 15.5.3: the return of triggered to false at the end of the time step affects
// neither an event control nor a wait.
// 15.5.3, 9.4.2 (ruling): an event control that starts while the state is true
// is not woken by a second trigger in the same time step, but is by the next
// trigger in a later one.
module t;
   event e;
   initial begin
      #1 -> e;
      fork
         @(e.triggered) $display("event control woke at %0d", $time);
         wait (!e.triggered) $display("wait woke at %0d", $time);
      join_none
      #0 -> e;
      #4 -> e;
   end
endmodule
