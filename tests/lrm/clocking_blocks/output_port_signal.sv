`timescale 1ns/1ns
// An output variable port of the module can be a clocking output.
module dut(input logic clk, output int v);
  clocking cb @(posedge clk);
    output v;
  endclocking

  initial @(cb) cb.v <= 5;
endmodule

module top;
  bit clk = 0;
  int v;

  dut d(clk, v);

  initial begin
    #10 clk = 1;
    #1 $display("v %0d", v);
  end
endmodule
