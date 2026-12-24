// 24.3: the simulation finishes when the initial procedures of all programs have
// ended, although the design still has events. A program without an initial
// procedure does not hold it off.
module top;
  initial #100 $display("still running");
  final $display("end at %0d", $time);
endmodule

program idle;
  int x = 1;
endprogram

program p1;
  initial #5;
endprogram

program p2;
  initial #20;
endprogram
