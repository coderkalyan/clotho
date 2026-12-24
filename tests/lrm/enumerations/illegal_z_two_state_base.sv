// 6.19: a value of z needs a 4-state base; bit is 2-state.
module top;
  enum bit [1:0] {IDLE = 1, ZZ = 'z} state;
  initial $display("done");
endmodule
