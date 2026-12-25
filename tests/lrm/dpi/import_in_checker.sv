// 17.2: a checker has no import declarations among its items.
checker watch;
  import "DPI-C" function void imp_a();
endchecker

module t;
  initial $display("illegal");
endmodule
