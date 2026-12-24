`timescale 1ns/1ns
// A #0 input is not sampled again when the program causes another pass through the
// active and Observed regions of the same time step.
module top;
  bit clk = 0;
  int v = 1;
  bit ack = 0;

  clocking cb @(posedge clk);
    input #0 v;
  endclocking

  initial #10 clk = 1;

  always @(v) if (v == 2) ack = 1;

  tb p();
endmodule

program tb;
  initial begin
    @(top.cb) $display("sampled %0d", top.cb.v);
    top.v = 2;
    wait (top.ack) $display("signal %0d, clockvar %0d", top.v, top.cb.v);
  end
endprogram
