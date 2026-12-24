// 11.4.1, 11.3.1, 6.12.1: with a real operand the operation is real, and only its result is rounded.
module top;
  int i;
  initial begin
    i = 5;
    i *= 1.5;
    $display("i=%0d", i);
    i = 5;
    i -= 0.5;
    $display("i=%0d", i);
  end
endmodule
