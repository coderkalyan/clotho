// 6.20, 6.20.6: an element of a const array is part of the constant and cannot be written.
module top;
  const int A [2] = '{1, 2};
  initial A[0] = 5;
endmodule
