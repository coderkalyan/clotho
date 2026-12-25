// 7.12.3, 11.6.1: the with expression and the sum both keep 8 bits: -56 + -76 wraps to 124.
module top;
  byte b[] = '{100, 90};
  int y;
  initial begin
    y = b.sum() with (item + item);
    $display("y=%0d", y);
  end
endmodule
