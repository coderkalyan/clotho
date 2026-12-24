// 15.5, 9.4.2.3: iff qualifies a named event. The condition is evaluated when
// the event is triggered, not when the condition changes.
module t;
   event e;
   bit en = 0;
   initial @(e iff en) $display("woke at %0d", $time);
   initial begin
      #1 -> e;
      #1 en = 1;
      #1 -> e;
   end
endmodule
