// 6.19: the literal's size must be that of the base type also when the base is the default int.
module top;
  enum {OFF, ON = 1'b1} v;
  initial $display("done");
endmodule
