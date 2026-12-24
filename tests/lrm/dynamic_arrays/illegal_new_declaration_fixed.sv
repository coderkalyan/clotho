// 7.5.1: an array whose leftmost dimension is fixed-size is not a dynamic array, though
// it contains dynamic subarrays, so its declaration cannot use new[].
module test;
  int a[1][2][] = new[4];
  int b[][] = new[4];
  initial $display("%0d", b.size());
endmodule
