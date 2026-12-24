// 16.12.14: an abort condition does not refer to the method triggered.
module top;
  bit clk, a, b;
  sequence s;
    @(posedge clk) a ##1 b;
  endsequence
  assert property (@(posedge clk) reject_on (s.triggered) a);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
