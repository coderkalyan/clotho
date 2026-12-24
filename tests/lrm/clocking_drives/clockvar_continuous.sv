// 14.16: a clockvar is not written by a continuous assignment.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  assign cb.v = 1;
endmodule
