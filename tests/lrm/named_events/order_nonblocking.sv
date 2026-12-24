// 15.5.4, 15.5.1: wait_order follows events triggered by ->>, in the order in
// which the triggers take effect.
module t;
   event a, b;
   initial repeat (2) begin
      wait_order (a, b) $display("a first at %0d", $time);
      else $display("b first at %0d", $time);
      #1;
   end
   initial begin
      #1 ->> a;
      ->> b;
      #2 ->> b;
      ->> a;
   end
endmodule
