// Sampling a clocking block input whose skew is not #1step is an error.
module top;
  bit clk;
  int v = 1;

  clocking cb @(posedge clk); input #2 v; endclocking always @(cb) $display("sampled=%0d", $sampled(cb.v));

  initial begin
    v = 2;
    #5 clk = 1;
    #5;
  end
endmodule
