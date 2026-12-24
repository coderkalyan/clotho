// 15.5.1: legal triggers, for comparison with the illegal_trigger designs.
module t;
   event e;
   event ev[2];
   logic x = 0;
   initial @e $display("e at %0d", $time);
   initial @(ev[1]) $display("ev[1] at %0d", $time);
   initial begin
      #1 x = 1;
      ->> #5 e;
      #1;
      -> ev[1];
   end
endmodule
