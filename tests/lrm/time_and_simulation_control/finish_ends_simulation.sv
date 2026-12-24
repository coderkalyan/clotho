// After $finish nothing more runs: not the caller, not the rest of the time
// step, not later events.
`timescale 1ns / 1ns
module top;
  logic clk = 0;
  logic flag = 0;
  always #1 clk = ~clk;
  always @(posedge flag) $display("nonblocking update went on");
  initial #5 $display("before");
  initial begin
    #10;
    $strobe("strobe went on");
    flag <= 1;
    $finish;
    $display("caller went on");
  end
  initial #20 $display("later event went on");
  initial #30 $finish;
endmodule
