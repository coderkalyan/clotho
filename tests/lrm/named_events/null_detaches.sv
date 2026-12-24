// 15.5.5.2: assigning null breaks the association with the synchronization
// queue, so a trigger of the variable no longer reaches a process in it.
module t;
   event e;
   initial @e $display("woke at %0d", $time);
   initial begin
      #1 e = null;
      #1 -> e;
      #1 $display("done at %0d", $time);
   end
endmodule
