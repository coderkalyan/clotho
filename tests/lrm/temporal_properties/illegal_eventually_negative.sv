// 16.12.11: the minimum of a constant_range of clock ticks is not negative.
// F.3.4.3.9 defines s_always, which 16.12.11 limits, by eventually.
module top;
  bit clk, a;
  assert property (@(posedge clk) eventually [-1:1] a);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
