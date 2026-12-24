// 35.5.5: an imported function shall explicitly specify a result type or void.
module t;
  import "DPI-C" function imp_none(input int a);
  initial $display("illegal");
endmodule
