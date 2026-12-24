// 16.12.1: a property with disable iff may not be the operand of a property operator.
module t;
  bit clk, rst, low;
  bit hi = 1;
  property p; disable iff (rst) low; endproperty a1: assert property (@(posedge clk) hi |-> p);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
