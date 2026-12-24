// 6.6.2: a uwire on a bidirectional terminal of a pass switch.
module top;
  wire w = 1'b1;
  uwire u; tran t (u, w);
endmodule
