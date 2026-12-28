// 10.10.3: an unpacked array concatenation cannot be an item of another one.
module top;
  int A3 [1:3] = '{1, 2, 3};
  int A9 [1:9];
  initial A9 = {A3, {4, 5, 6, 7, 8, 9}};
endmodule
