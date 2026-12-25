// 7.12.3: xor() is the bitwise XOR of the elements, or of the with values. No parentheses.
module top;
  byte b[] = '{1, 2, 3, 4};
  int y;
  initial begin
    y = b.xor;
    $display("plain %0d", y);
    y = b.xor with (item + 4);
    $display("with %0d", y);
  end
endmodule
