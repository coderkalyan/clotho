// 35.5.4: an explicit linkage name shall be a C identifier once it is unescaped.
module t;
  import "DPI-C" \a+b = function void imp_a();
  initial $display("illegal");
endmodule
