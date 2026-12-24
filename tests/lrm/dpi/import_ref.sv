// 35.5.4: the qualifier ref cannot be used in an import.
module t;
  import "DPI-C" function void imp_ref(ref int a);
  initial $display("illegal");
endmodule
