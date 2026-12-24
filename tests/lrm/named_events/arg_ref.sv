// 13.5.2, 15.5.5: an event assigned to a ref argument is seen in the caller's
// variable before the task returns.
module t;
   event src, e;
   task automatic replace(ref event ev);
      ev = src;
      #5;
   endtask
   initial begin
      replace(e);
      $display("returned at %0d", $time);
   end
   initial #2 $display("during: %b", e == src);
endmodule
