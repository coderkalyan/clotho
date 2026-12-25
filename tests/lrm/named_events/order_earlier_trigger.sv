// 15.5.4 (ruling): wait_order ignores a trigger of an event after the first in
// the list that came before it started, in the same time step. The trigger is
// no failure, and does not count towards success either.
module t;
   event a, b;
   initial begin
      #1 -> b;
      wait_order (a, b) $display("after b: ok at %0d", $time);
      else $display("after b: fail at %0d", $time);
      #1 -> a;
      -> b;
      wait_order (a, b) $display("after a, b: ok at %0d", $time);
      else $display("after a, b: fail at %0d", $time);
   end
   initial begin
      #2 -> a;
      #1 -> b;
      #3 -> b;
   end
endmodule
