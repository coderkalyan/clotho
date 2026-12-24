// 15.5, 15.5.1: changing the index in an event control does not make an event
// occur, and leaves the process in the queue of the element it waits for.
module t;
   event ev[2];
   int i = 0;
   initial @(ev[i]) $display("woke at %0d", $time);
   initial begin
      #1 i = 1;
      #1 -> ev[1];
      #1 -> ev[0];
   end
endmodule
