// 35.5.6, 35.6.1.1: a queue is not a permitted argument type.
module t;
  import "DPI-C" function void imp_a(input int q [$]);
  initial $display("illegal");
endmodule
