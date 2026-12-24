// 11.2.2, 6.22.2: fixed-size arrays of different sizes are not equivalent, so
// they cannot be compared.
module t;
  int x[3];
  int y[4];
  initial $display("%b", x == y);
endmodule
