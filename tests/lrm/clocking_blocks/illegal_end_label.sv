// The name after endclocking must be the name of the block.
module top;
  bit clk = 0;

  clocking cb @(posedge clk);
  endclocking : other

  initial #10 clk = 1;
endmodule
