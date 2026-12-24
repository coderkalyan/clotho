// 15.5.1, 15.5.5, 13.5.1: ->> triggers the event its operand refers to, also
// when the process that executed it has ended, or the operand is a formal
// argument of a task that has ended.
module t;
   event a, b, c;
   event c2 = c;
   task automatic fire(event ev, int d);
      ->> #d ev;
   endtask
   initial @a $display("ended process: %0d", $time);
   initial @b $display("ended task: %0d", $time);
   initial @c $display("merged: %0d", $time);
   initial begin
      #1;
      fork
         ->> #1 a;
      join_none
      fire(b, 2);
      #3 ->> c2;
   end
endmodule
