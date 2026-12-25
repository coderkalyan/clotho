// 16.8.1 by 16.12.18: a class handle is not cast compatible with an int formal.
module top;
  class C; endclass
  bit clk;
  C h;
  property is_zero(int x); x == 0; endproperty a1: assert property (@(posedge clk) is_zero(h));
endmodule
