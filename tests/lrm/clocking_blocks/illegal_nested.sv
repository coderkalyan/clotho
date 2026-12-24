// Clocking blocks cannot be nested.
module top;
  bit clk = 0;

  clocking outer @(posedge clk);
    clocking inner @(negedge clk); endclocking
  endclocking

  initial #10 clk = 1;
endmodule
