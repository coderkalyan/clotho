// 16.12.22 c: the antecedent of |=> admits at least one match, empty or not.
module top;
  bit clk, a, b;
  assert property (@(posedge clk) a intersect (a ##1 a) |=> b);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
