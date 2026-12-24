// 15.5.4: an event that occurred in the prescribed order can be triggered
// again without a failure.
module t;
   event a, b, c;
   initial
      wait_order (a, b, c) $display("ok at %0d", $time);
      else $display("fail at %0d", $time);
   initial begin
      #1 -> a;
      #1 -> a;
      #1 -> b;
      #1 -> a;
      #1 -> c;
   end
endmodule
