// 15.5.4: wait_order fails as soon as an event is triggered before the one
// preceding it in the list, and executes only the else statement.
module t;
   event a, b, c;
   initial
      wait_order (a, b, c) $display("ok at %0d", $time);
      else $display("fail at %0d", $time);
   initial begin
      #1 -> a;
      #1 -> c;
      #1 -> b;
      #1 -> c;
   end
endmodule
