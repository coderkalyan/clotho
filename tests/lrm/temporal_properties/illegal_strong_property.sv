// 16.12.2: the operand of strong is a sequence, not a property.
module top;
  bit clk, a;
  assert property (@(posedge clk) strong(nexttime a));
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
