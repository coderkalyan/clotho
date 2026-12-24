// 35.5.6: a struct is permitted only if each of its members has a permitted type.
module t;
  typedef struct {int id; event done;} job_t;
  import "DPI-C" function void imp_a(input job_t j);
  initial $display("illegal");
endmodule
