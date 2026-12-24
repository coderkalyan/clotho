`timescale 1ns/1ns
// A static variable of a named procedural block can be a clocking signal.
module top;
  bit clk = 0;

  initial begin : blk
    static int s = 4;
    #10 s = 5;
    clk = 1;
  end

  clocking cb @(posedge clk);
    input v = blk.s;
  endclocking

  initial @(cb) $display("v %0d", cb.v);
endmodule
