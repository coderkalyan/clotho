// 35.5.4: an import has at most one property.
module t;
  import "DPI-C" context pure function int imp_both(input int a);
  initial $display("illegal");
endmodule
