// 11.4.3, 11.3.1, 6.12, a ruling: a division with a real operand has a real
// result, which cannot be x, so a zero divisor gives the IEEE 754 quotient: an
// infinity, or for 0.0 / 0.0 a NaN, which is not equal to itself.
module test;
  real one = 1.0, zero = 0.0, nan;
  int  izero = 0;
  initial begin
    $display("1.0 / 0.0 > 1e300: %b", one / zero > 1e300);
    $display("-1.0 / 0.0 < -1e300: %b", -one / zero < -1e300);
    $display("1.0 / integer 0 > 1e300: %b", one / izero > 1e300);
    nan = zero / zero;
    $display("0.0 / 0.0 equals itself: %b", nan == nan);
  end
endmodule
