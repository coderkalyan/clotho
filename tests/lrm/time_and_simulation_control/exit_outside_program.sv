// $exit from a thread that did not begin in a program is ignored, also while a
// program is running.
`timescale 1ns / 1ns
program worker;
  initial #10 $display("program done");
endprogram

module top;
  worker p();
  initial begin
    #5 $exit();
    $display("caller went on");
    #1 $display("time went on");
  end
endmodule
