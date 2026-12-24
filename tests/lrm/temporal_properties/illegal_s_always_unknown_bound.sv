// 16.12.11: a bound with an x bit is not a non-negative integer. A comparison of
// the two bounds is x here, which must not pass for "in order".
module top;
  bit clk, a;
  assert property (@(posedge clk) s_always [0:4'b0x01] a);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
