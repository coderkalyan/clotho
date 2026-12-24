// 11.3.1: a shortreal operand makes the result shortreal, unless another
// operand is real. 2**24 + 1 does not fit a shortreal.
module test;
  shortreal s = 16777216.0;
  int  ione = 1;
  real rone = 1.0;
  initial begin
    $display("shortreal + int = %0.1f", s + ione);
    $display("shortreal + real = %0.1f", s + rone);
  end
endmodule
