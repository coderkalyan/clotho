// Only a default clocking block may be unnamed.
module top;
  bit clk = 0;
  int x = 1;

  clocking @(posedge clk);
    input x;
  endclocking

  initial #10 clk = 1;
endmodule
