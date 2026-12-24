`timescale 1ns/1ns
// A default clocking block may be unnamed. Its clockvars are not names of the module.
module top;
  bit clk = 0;
  int x = 1;
  int y = 2;

  default clocking @(posedge clk);
    input x = y;
  endclocking

  initial begin
    #10 clk = 1;
    #1 $display("x %0d", x);
  end
endmodule
