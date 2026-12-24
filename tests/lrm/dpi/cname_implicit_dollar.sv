// 35.4, 35.5.4: a simple identifier with a dollar sign is not a C identifier.
module t;
  import "DPI-C" function void imp$a();
  initial $display("illegal");
endmodule
