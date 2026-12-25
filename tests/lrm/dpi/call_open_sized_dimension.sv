// 35.5.6.1: only the unsized dimension of a formal matches any size.
module t;
  import "DPI-C" function void imp_a(input int a [][3]);
  int b [5][4];
  initial imp_a(b);
endmodule
