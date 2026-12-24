// $finish in a final procedure ends the simulation at once: the rest of the
// procedure does not run, the other final procedure does not run, and neither
// starts again. The two are alike because either may be first.
module top;
  initial #5 $finish;

  final begin
    $display("before");
    $finish;
    $display("after");
  end

  final begin
    $display("before");
    $finish;
    $display("after");
  end
endmodule
