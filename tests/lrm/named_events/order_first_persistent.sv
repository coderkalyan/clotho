// 15.5.4: the first event in the list can be one already triggered in the time
// step in which wait_order starts.
module t;
   event a, b;
   initial begin
      #1 -> a;
      wait_order (a, b) $display("ok at %0d", $time);
      else $display("fail at %0d", $time);
   end
   initial #3 -> b;
endmodule
