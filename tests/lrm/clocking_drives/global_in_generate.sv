// 14.14: no global clocking declaration in a generate block.
module t;
  bit clk;
  if (1) begin : g
    global clocking a @(posedge clk); endclocking
  end
endmodule
