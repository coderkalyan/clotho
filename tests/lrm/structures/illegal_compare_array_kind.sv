// 11.2.2, 6.22.2: a fixed-size and a dynamic array can be assigned to each
// other but are not equivalent, so they cannot be compared.
module t;
  int x[3];
  int y[];
  initial $display("%b", x == y);
endmodule
