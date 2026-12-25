// 35.5.5: of the bit and logic types, only scalars are permitted results.
module t;
  import "DPI-C" function bit [15:0] imp_a(input int a);
  initial $display("illegal");
endmodule
