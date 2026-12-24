// 14.16: a clockvar is not written by a blocking assignment.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial begin
    cb.v = 1;
  end
endmodule
