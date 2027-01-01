// 16.9.3, 16.13.6: the sequence method matched is not allowed in the operand
// of a sampled value function, also when it is only part of the operand.
module matched_operand;
  bit clk1 = 0, clk2 = 0;
  bit a = 0, b = 0;

  sequence s;
    @(posedge clk1) a ##1 b;
  endsequence

  cover property (@(posedge clk2) s.matched && a);
  cover property (@(posedge clk2)
    $past(s.matched && a));

  initial begin
    #5 clk1 = 1;
    #5 clk2 = 1;
  end
endmodule
