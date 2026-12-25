// 6.19: two names may not have the same value, also when that value has an x.
module top;
  enum logic [1:0] {A = 2'b0x, B = 2'b0x} v;
  initial $display("done");
endmodule
