// 16.7: the second bound of a cycle_delay_const_range_expression, which is what
// s_eventually takes (16.12.13), is not less than the first.
module top;
  bit clk, a;
  assert property (@(posedge clk) s_eventually [3:1] a);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
