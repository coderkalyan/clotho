`timescale 1ns/1ns
// One signal may have an input item and an output item, of which inout is the short form.
module top;
  bit clk = 0;
  int v = 0;

  clocking cb @(posedge clk);
    input v;
    output v;
  endclocking

  initial repeat (10) #1 v++;
  initial #10 clk = 1;

  initial begin
    @(cb) $display("sampled %0d", cb.v);
    cb.v <= 100;
    @(v) $display("driven to %0d at %0d", v, $time);
  end
endmodule
