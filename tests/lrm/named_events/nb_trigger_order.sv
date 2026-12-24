// 15.5.1, 4.6: ->> creates a nonblocking assign update event, so it takes
// effect after a nonblocking assignment executed before it.
module t;
   event e;
   bit q = 0;
   initial @e $display("q = %b", q);
   initial begin
      #1 q <= 1;
      ->> e;
   end
endmodule
