`timescale 1ns/1ns
// A program that waits for the clock itself, driven by a module, reads the new sample.
module top;
  bit clk = 0;
  int v = 1;

  clocking cb @(posedge clk);
    input v;
  endclocking

  initial begin
    #10 clk = 1;
    #5  v = 2;
    #5  clk = 0;
    #10 clk = 1;
  end

  tb p();
endmodule

program tb;
  initial repeat (2) @(posedge top.clk) $display("%0d", top.cb.v);
endprogram
