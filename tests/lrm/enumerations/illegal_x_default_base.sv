// 6.19: a value of x needs a 4-state base; the default int is 2-state.
module top;
  enum {IDLE = 1, XX = 'x} state;
  initial $display("done");
endmodule
