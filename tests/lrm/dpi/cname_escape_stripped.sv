// 35.4: the backslash is not part of a linkage name, so these two names are the same.
module t;
  import "DPI-C" shared = function void imp_a(input int a);
  import "DPI-C" \shared = function void imp_b(input real a);
  initial $display("illegal");
endmodule
