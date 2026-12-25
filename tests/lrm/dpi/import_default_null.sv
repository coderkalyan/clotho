// 6.16, 13.5.3: null is not a value of a string, so it cannot be the default of one.
module t;
  import "DPI-C" function void imp_a(input string s = null);
  initial $display("illegal");
endmodule
