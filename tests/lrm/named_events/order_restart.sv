// 15.5.4: each execution of wait_order starts the sequence from its first
// event.
module t;
   event a, b;
   initial repeat (2) begin
      wait_order (a, b) $display("ok at %0d", $time);
      else $display("fail at %0d", $time);
      #1;
   end
   initial begin
      #1 -> a;
      #1 -> b;
      #2 -> b;
   end
endmodule
