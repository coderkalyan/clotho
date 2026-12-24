// 6.11 Table 6-8: a byte is an 8-bit signed integer or an ASCII character.
module top;
  byte b;
  initial begin
    b = "A";
    $display("%c %0d", b, b);
  end
endmodule
