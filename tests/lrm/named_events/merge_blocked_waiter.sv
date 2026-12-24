// 15.5.5.1: a process blocked on e2 when e1 is assigned to it is unblocked
// neither by the assignment nor by a later trigger of e2.
// 15.5, 15.5.1 (ruling): it stays in the queue of the old object, so a trigger
// through another variable that still refers to that object unblocks it.
module t;
   event e1, e2;
   event old = e2;
   initial @e2 $display("e2 waiter at %0d", $time);
   initial @e1 $display("e1 waiter at %0d", $time);
   initial begin
      #1 e2 = e1;
      #1 -> e2;
      #1 -> old;
   end
endmodule
