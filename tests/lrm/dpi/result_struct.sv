// 35.5.5: an import cannot return a struct, though it can take one as an argument.
module t;
  typedef struct {int x; int y;} point_t;
  import "DPI-C" function point_t imp_a(input int a);
  initial $display("illegal");
endmodule
