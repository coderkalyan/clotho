// 6.19, footnote 19: a packed structure is integral, but not an integer atom or vector type.
module top;
  typedef struct packed {bit [1:0] hi; bit [1:0] lo;} pair_t;
  enum pair_t {A, B} v;
  initial $display("done");
endmodule
