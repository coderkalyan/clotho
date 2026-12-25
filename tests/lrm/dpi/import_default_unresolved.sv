// 13.5.3: a default that cannot be resolved is illegal, though the import is never called.
module t;
  import "DPI-C" function void imp_a(input int a = missing);
  initial $display("illegal");
endmodule
