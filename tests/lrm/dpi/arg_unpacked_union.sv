// 35.5.6: only the packed forms of a union are permitted.
module t;
  typedef union {int i; bit [7:0] b;} either_t;
  import "DPI-C" function void imp_a(input either_t u);
  initial $display("illegal");
endmodule
