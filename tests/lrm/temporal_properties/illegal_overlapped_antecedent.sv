// 16.12.22 b: the antecedent of |-> admits a nonempty match.
module top;
  bit clk, a, b;
  assert property (@(posedge clk) a[*0] |-> b);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
