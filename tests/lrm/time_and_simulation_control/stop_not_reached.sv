// $stop is accepted with and without an argument, and acts only when executed.
`timescale 1ns / 1ns
module top;
  int stopping = 0;
  initial begin
    if (stopping != 0) $stop;
    if (stopping != 0) $stop(0);
    if (stopping != 0) $stop(stopping);
    $display("not stopped");
  end
endmodule
