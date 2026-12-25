// 35.5.6.1: an unsized packed dimension shall be the only packed dimension.
module t;
  import "DPI-C" function void imp_a(input logic [][7:0] a);
  initial $display("illegal");
endmodule
