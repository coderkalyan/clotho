// 6.19, footnote 19: a base named by a typedef of an atom type takes no packed dimension.
module top;
  typedef byte small_t;
  enum small_t [3:0] {A, B} v;
  initial $display("done");
endmodule
