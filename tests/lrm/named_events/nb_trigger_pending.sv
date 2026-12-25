// 15.5.1: each ->> creates its own update event. A later one does not replace
// one that is still pending.
module t;
   event e;
   always @e $display("e at %0d", $time);
   initial begin
      ->> #7 e;
      ->> #3 e;
   end
endmodule
