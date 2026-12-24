// 35.5.6.1: unpacked dimensions are matched one by one, so their number shall agree.
module t;
  import "DPI-C" function void imp_a(input int a [][]);
  int b [4];
  initial imp_a(b);
endmodule
