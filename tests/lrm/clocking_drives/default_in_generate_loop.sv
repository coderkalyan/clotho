// 14.12: a default clocking in a loop of two iterations is two in one module.
module t;
  bit clk;
  for (genvar i = 0; i < 2; i++) begin : g
    default clocking cb @(posedge clk); endclocking
  end
endmodule
