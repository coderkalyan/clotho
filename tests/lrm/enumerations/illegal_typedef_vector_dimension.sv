// 6.19, Syntax 6-5: a base has at most one packed dimension, that of the typedef included.
module top;
  typedef logic [3:0] nibble_t;
  enum nibble_t [1:0] {A, B} v;
  initial $display("done");
endmodule
