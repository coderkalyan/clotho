// 15.5.1, 4.6: two ->> take effect in the order they were executed. The iff
// condition is evaluated when the event occurs (9.4.2.3), so each waiter wakes
// only if the other event has not been triggered yet.
module t;
   event a, b;
   always @(a iff !b.triggered) $display("a first at %0d", $time);
   always @(b iff !a.triggered) $display("b first at %0d", $time);
   initial begin
      #1 ->> a;
      ->> b;
      #2 ->> b;
      ->> a;
   end
endmodule
