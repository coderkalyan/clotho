// An event still scheduled for a later time never executes, and the final
// procedure sees the time of the $finish.
module top;
  initial #10 $finish;
  initial #20 $display("late");

  final $display("final t=%0d", $time);
endmodule
