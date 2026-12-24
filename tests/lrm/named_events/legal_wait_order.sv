// 15.5.4: wait_order succeeds when the events are triggered in order.
module t;
   event a, b, ev[2];
   task w;
      wait_order (a, b) $display("ok at %0d", $time); else $display("fail at %0d", $time);
   endtask
   initial w();
   initial begin
      #1 -> a;
      #1 -> b;
   end
endmodule
