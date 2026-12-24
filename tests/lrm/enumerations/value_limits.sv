// 6.19: the extreme values of the base type are allowed, given or reached by increment.
module top;
  enum byte {LOW = -128, HIGH = 127} given_signed;
  enum bit [1:0] {TWO = 2, THREE} reached_unsigned;
  enum bit signed [1:0] {N2 = -2, N1, P0, P1} reached_signed;
  initial begin
    $display("%0d %0d", LOW, HIGH);
    $display("%0d %0d", TWO, THREE);
    $display("%0d %0d %0d %0d", N2, N1, P0, P1);
  end
endmodule
