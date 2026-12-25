// 35.7, 35.5.5: the restriction on result types holds for exported functions too.
module t;
  typedef struct {int x; int y;} point_t;
  function point_t f(point_t a); return a; endfunction export "DPI-C" function f;
  initial $display("illegal");
endmodule
