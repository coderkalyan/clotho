// 15.5.4: triggers out of order fail also within one time step, although both
// events are in the triggered state at its end.
module t;
   event a, b;
   initial
      wait_order (a, b) $display("ok at %0d", $time);
      else $display("fail at %0d", $time);
   initial begin
      #1;
      -> b;
      -> a;
   end
endmodule
