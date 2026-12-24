// A name is declared at most once for each direction.
module top;
  bit clk = 0;
  int v = 0;

  clocking cb @(posedge clk);
    input #1 v;
    input #2 v;
  endclocking

  initial #10 clk = 1;
endmodule
