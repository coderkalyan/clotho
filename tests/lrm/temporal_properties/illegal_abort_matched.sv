// 16.12.14: an abort condition does not refer to the method matched.
module top;
  bit c1, c2, a, b;
  sequence s;
    @(posedge c1) a ##1 b;
  endsequence
  assert property (@(posedge c2) reject_on (s.matched) a);
  initial begin
    #5 c2 = 1;
    #5 $finish;
  end
endmodule
