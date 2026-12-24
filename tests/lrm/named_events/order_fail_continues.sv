// 15.5.4: with an else clause a failure is no error, also when the clause is a
// null statement, and execution continues after the wait_order.
module t;
   event a, b;
   initial begin
      wait_order (a, b) else;
      $display("continued at %0d", $time);
   end
   initial begin
      #1 -> b;
      #1 -> a;
      #1 -> b;
   end
endmodule
