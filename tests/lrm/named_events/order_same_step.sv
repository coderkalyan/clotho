// 15.5.4: triggers in the prescribed order succeed when one follows the other
// at once, whether or not the waiting process runs in between.
module t;
   event a, b;
   initial
      wait_order (a, b) $display("ok at %0d", $time);
      else $display("fail at %0d", $time);
   initial begin
      #1;
      -> a;
      -> b;
   end
endmodule
