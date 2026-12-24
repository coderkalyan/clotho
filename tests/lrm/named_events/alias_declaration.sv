// 6.17, 15.5.3: an event declared with another as its initial value refers to
// the same synchronization object.
module t;
   event done;
   event done_too = done;
   initial begin
      @done_too $display("done_too at %0d", $time);
      @done $display("done at %0d", $time);
   end
   initial begin
      #1 -> done;
      #1 -> done_too;
   end
endmodule
