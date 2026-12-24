// 6.13, A.2.7: void is not an argument type; an empty list is written ().
module t;
  import "DPI-C" function int imp_a(void);
  initial $display("illegal");
endmodule
