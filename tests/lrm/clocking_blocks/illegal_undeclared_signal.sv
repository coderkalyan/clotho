// A clocking signal must exist; no net is declared implicitly for it.
module top;
  bit clk = 0;

  clocking cb @(posedge clk);
    input missing;
  endclocking

  initial #10 clk = 1;
endmodule
