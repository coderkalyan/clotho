// 7.7: a dynamic array shall not be passed to an unsized output formal of an import.
module t;
  import "DPI-C" function void imp_fill(output int a []);
  int d [];
  initial imp_fill(d);
endmodule
