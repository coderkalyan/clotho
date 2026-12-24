// 15.5.2: a trigger executed before the @ does not unblock it.
module t;
   event e;
   initial begin
      #1 -> e;
      @e $display("woke at %0d", $time);
   end
   initial #5 -> e;
endmodule
