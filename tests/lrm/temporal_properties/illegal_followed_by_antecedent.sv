// 16.12.22 b: s #-# p is not (s |-> not p) by 16.12.9, so s admits a nonempty
// match.
module top;
  bit clk, a, b;
  assert property (@(posedge clk) a[*0] #-# b);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
