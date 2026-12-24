// 35.5.6, 35.6.1.1: an associative array is not a permitted argument type.
module t;
  import "DPI-C" function void imp_a(input int a [string]);
  initial $display("illegal");
endmodule
