// 15.5.1, 9.4.5: ->> with an event control over a list. One trigger is one
// occurrence, also when two names in the list refer to the same event
// (15.5.5.1) or a task triggers its argument (15.5.3). A control that has
// occurred has no effect on a later ->> of the same event.
module t;
   event a, b, c, f;
   task trig(event ev);
      -> ev;
   endtask
   always @f $display("merged: %0d", $time);
   initial begin
      a = b;
      #5 ->> repeat (2) @(a or b) f;
      #1 -> a;
      #1 -> b;
      #1 -> a;
      #1 ->> @(a or b) f;
      #1 trig(a);
      #1 ->> @(c) f;
      #1 -> a;
      #1 -> c;
   end
endmodule
