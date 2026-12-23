// 12.7.3, 20.7: type definitions are expanded before dimensions are numbered.
module t;
  typedef int row_t [1:3];
  row_t m [2];

  initial
    foreach (m[i, j]) $display("%0d %0d", i, j);
endmodule
