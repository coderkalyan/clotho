// 15.5.4: each process executing a wait_order follows the sequence from its own
// start.
module t;
   event a, b;
   string result[2];
   task automatic watch(int id);
      wait_order (a, b) result[id] = "ok";
      else result[id] = "fail";
   endtask
   initial watch(0);
   initial #2 watch(1);
   initial begin
      #1 -> a;
      #2 -> b;
      #1 $display("started before a: %s", result[0]);
      $display("started after a: %s", result[1]);
   end
endmodule
