// 15.5.1, 6.17: each element of an event array is its own event, and the
// index in a trigger can be a variable.
module t;
   event ev[3];
   int i;
   initial @(ev[0]) $display("ev[0] at %0d", $time);
   initial @(ev[1]) $display("ev[1] at %0d", $time);
   initial @(ev[2]) $display("ev[2] at %0d", $time);
   initial begin
      #1 i = 2;
      -> ev[i];
      #1 i = 0;
      -> ev[i];
      #1 i = 1;
      -> ev[i];
   end
endmodule
