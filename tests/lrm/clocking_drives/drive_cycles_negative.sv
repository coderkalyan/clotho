// 14.11: a constant count that is negative is an error in a drive too.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial begin
    cb.v <= ##(-1) 1;
  end
endmodule
