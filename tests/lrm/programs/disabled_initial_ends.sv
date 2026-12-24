// 24.3, 9.6.2: a program initial procedure whose only block is disabled has
// ended, and no longer holds off the implicit $finish.
module top;
  p1 u1();
  p2 u2();
  initial #100 $display("still running");
  final $display("end at %0d", $time);
endmodule

program p1;
  initial begin : work
    #300;
  end
endprogram

program p2;
  initial #5 disable top.u1.work;
endprogram
