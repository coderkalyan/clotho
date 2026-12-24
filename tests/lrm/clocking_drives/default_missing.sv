// 14.11: ## needs a default clocking; a clocking block that is not the default
// does not serve.
module t;
  bit clk;
  clocking cb @(posedge clk); endclocking
  initial begin
    ##1;
    $display("done");
  end
endmodule
