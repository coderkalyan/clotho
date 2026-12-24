// 15.5.4: without an action block, wait_order suspends the process until the
// sequence is complete and execution then continues.
module t;
   event a, b;
   initial begin
      wait_order (a, b);
      $display("continued at %0d", $time);
   end
   initial begin
      #1 -> a;
      #1 -> b;
   end
endmodule
