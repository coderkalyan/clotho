// 14.16: a drive with a nonzero cycle delay updates the signal in a future time
// step. The clocking block event still to come at 5 is not the cycle it waits for.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial repeat (6) #5 clk = !clk;
  always @(v) $display("%0d v=%b", $time, v);
  initial begin
    @(posedge clk);
    cb.v <= ##1 1;
  end
endmodule
