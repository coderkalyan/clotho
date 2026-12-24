// 16.12.7: strong(a) is a property, and an antecedent is a sequence.
module top;
  bit clk, a, b;
  assert property (@(posedge clk) strong(a) |-> b);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
