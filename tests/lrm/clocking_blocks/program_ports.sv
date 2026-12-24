`timescale 1ns/1ns
// A clocking block in a program samples the program's input ports.
module top;
  bit clk = 0;
  int data = 1;

  tb p(clk, data);

  initial begin
    #10 data = 2; clk = 1;
    #10 clk = 0;
    #10 data = 3; clk = 1;
  end
endmodule

program tb(input logic clk, input integer data);
  clocking cb @(posedge clk);
    input data;
  endclocking

  initial repeat (2) @(cb) $display("at %0d: %0d", $time, cb.data);
endprogram
