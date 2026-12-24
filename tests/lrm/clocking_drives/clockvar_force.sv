// 14.16: a clockvar is not written by force.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial begin
    force cb.v = 1;
  end
endmodule
