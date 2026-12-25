// 35.5.6, 35.6.1.1: [] in a struct member is a dynamic array, not an open array.
module t;
  typedef struct {int d [];} list_t;
  import "DPI-C" function void imp_a(input list_t x);
  initial $display("illegal");
endmodule
