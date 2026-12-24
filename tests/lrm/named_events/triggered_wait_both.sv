// 15.5.3: a wait on two triggered states needs both triggers in one time step.
module t;
   event a, b;
   initial wait (a.triggered && b.triggered) $display("both at %0d", $time);
   initial begin
      #1 -> a;
      #1 -> b;
      #1 -> a;
      -> b;
   end
endmodule
