// $finish with an argument of 2 prints a diagnostic. The argument is an
// expression, and it is not an exit status.
`timescale 1ns / 1ns
module top;
  int level = 2;
  initial begin
    $display("before");
    #1 $finish(level);
  end
  initial #5 $display("went on");
endmodule
