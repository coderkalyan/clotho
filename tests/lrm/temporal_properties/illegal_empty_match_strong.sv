// 16.12.22 a: the operand of strong is a sequence used as a property.
module top;
  bit clk, a;
  assert property (@(posedge clk) strong(a[*0:2]));
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
