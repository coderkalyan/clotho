`timescale 1ns/1ns
// "enable = other" samples other, although the scope has a variable named enable too.
module top;
  bit clk = 0;
  int enable = 1;
  int other = 2;

  clocking cb @(posedge clk);
    input enable = other;
  endclocking

  initial #10 clk = 1;

  initial @(cb) $display("clockvar %0d, variable %0d", cb.enable, enable);
endmodule
