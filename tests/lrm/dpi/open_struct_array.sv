// 35.5.6.1: an open array can have elements of an unpacked struct type.
module t;
  typedef struct {int i; bit [3:0] b;} rec_t;
  import "DPI-C" function void imp_recs(input rec_t a [][]);
  initial $display("open array of structs accepted");
endmodule
