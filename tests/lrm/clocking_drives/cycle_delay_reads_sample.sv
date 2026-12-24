// 14.11, 14.13: ## waits for the clocking block event, which follows the update
// of the sampled inputs, so the process reads this cycle's samples.
module t;
  bit clk;
  int d = 1;
  default clocking cb @(posedge clk);
    input d;
  endclocking
  initial repeat (4) #5 clk = !clk;
  initial #12 d = 2;
  initial begin
    ##1;
    $display("%0d %0d", $time, cb.d);
    ##1;
    $display("%0d %0d", $time, cb.d);
  end
endmodule
