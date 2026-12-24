// 6.19, 6.19.2: R[2] generates the name R1, which may not be given a second value.
module top;
  enum {R[2], R1 = 5} v;
  initial $display("done");
endmodule
