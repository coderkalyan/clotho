// 14.16: the output skew is added to the cycle delay.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output #3 v;
  endclocking
  initial repeat (8) #5 clk = !clk;
  always @(v) $display("%0d v=%b", $time, v);
  initial begin
    @(cb);
    cb.v <= ##2 1;
  end
endmodule
