// 11.4.13: the left operand shall be singular; an unpacked array is not.
module top;
  int arr [2];
  bit r;
  initial r = arr inside {1, 2};
endmodule
