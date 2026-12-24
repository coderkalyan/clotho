// 24.3, 9.7: a program initial procedure terminated by kill() has ended, and no
// longer holds off the implicit $finish.
module top;
  process h;
  p1 u1();
  p2 u2();
  initial #100 $display("still running");
  final $display("end at %0d", $time);
endmodule

program p1;
  initial begin
    top.h = process::self();
    #200;
  end
endprogram

program p2;
  initial #5 top.h.kill();
endprogram
