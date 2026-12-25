// 15.5.3: a task that triggers its event argument triggers the event passed in
// each call.
module t;
   event a, b;
   task trigger(event ev);
      -> ev;
   endtask
   initial @a $display("a at %0d", $time);
   initial @b $display("b at %0d", $time);
   initial begin
      #1 trigger(a);
      #1 trigger(b);
   end
endmodule
