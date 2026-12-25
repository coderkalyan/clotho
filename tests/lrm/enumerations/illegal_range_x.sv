// 6.19, 6.19.2: the value given to A[2] is that of A0; A1 would be a name after one with x.
module top;
  enum logic [1:0] {A[2] = 2'b0x} v;
  initial $display("done");
endmodule
