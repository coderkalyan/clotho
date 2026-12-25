// 35.5.5, H.7.3: an enumeration with a vector as its base type is not a permitted result.
module t;
  typedef enum bit [3:0] {LOW, HIGH} level_t;
  import "DPI-C" function level_t imp_a(input int a);
  initial $display("illegal");
endmodule
