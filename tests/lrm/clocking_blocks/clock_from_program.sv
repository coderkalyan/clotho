`timescale 1ns/1ns
// The clock edge comes from a program. A process waiting for the clocking block still reads
// the updated sample, which is neither the declared nor the current value of the signal.
module top;
  bit clk = 0;
  int v = 1;

  clocking cb @(posedge clk);
    input v;
  endclocking

  initial #5 v = 2;

  tb p();
endmodule

program tb;
  initial @(top.cb) $display("v %0d", top.cb.v);

  initial #10 begin
    top.v = 3;
    top.clk = 1;
  end
endprogram
