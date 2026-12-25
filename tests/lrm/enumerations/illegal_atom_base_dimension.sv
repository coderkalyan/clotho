// 6.19, Syntax 6-5: an integer atom type as the base takes no packed dimension.
module top;
  enum int [3:0] {A, B} v;
  initial $display("done");
endmodule
