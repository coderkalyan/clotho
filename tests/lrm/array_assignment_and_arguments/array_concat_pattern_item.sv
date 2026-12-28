// 10.10.1: an assignment pattern without a type has no type of its own, so it cannot be an item.
module top;
  int A3 [1:3] = '{1, 2, 3};
  int A9 [1:9];
  initial A9 = {A3, '{4, 5, 6, 7, 8, 9}};
endmodule
