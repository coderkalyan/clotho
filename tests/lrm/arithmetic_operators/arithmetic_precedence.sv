// 11.3.2: ** binds before * / %, which bind before + and -; operators of one
// row associate left to right.
module test;
  int i2 = 2, i3 = 3, i4 = 4, i7 = 7, i10 = 10;
  initial begin
    $display("7 / 2 * 2 = %0d", i7 / i2 * i2);
    $display("7 * 3 %% 4 = %0d", i7 * i3 % i4);
    $display("10 - 4 - 3 = %0d", i10 - i4 - i3);
    $display("2 + 3 * 4 = %0d", i2 + i3 * i4);
    $display("2 * 3 ** 2 = %0d", i2 * i3 ** i2);
  end
endmodule
