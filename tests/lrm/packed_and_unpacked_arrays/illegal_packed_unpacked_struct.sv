module top;
  typedef struct {
    bit [3:0] a;
    bit [3:0] b;
  } rec_t;
  rec_t [1:0] v;
  initial $display("done");
endmodule
