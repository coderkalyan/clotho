// 16.12.22 a: a sequence that is an operand of until is used as a property.
module top;
  bit clk, a, b;
  assert property (@(posedge clk) a[*0:2] until b);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
