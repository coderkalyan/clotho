// 14.12: default clockings in two generate blocks are two in one module.
module t;
  bit clk;
  if (1) begin : g
    default clocking a @(posedge clk); endclocking
  end
  if (1) begin : h
    default clocking b @(negedge clk); endclocking
  end
endmodule
