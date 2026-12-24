// 6.19: a name without a value may not follow a name whose value has an x, even in one bit.
module top;
  enum logic [1:0] {IDLE, XX = 2'b0x, S1} state;
  initial $display("done");
endmodule
