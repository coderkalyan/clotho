// 6.19: a value is evaluated in the context of a cast to the base type, here 40 bits.
module top;
  enum bit [39:0] {ALL = '1, SHIFTED = 1 << 35} v;
  initial begin
    $display("%h", ALL);
    $display("%h", SHIFTED);
  end
endmodule
