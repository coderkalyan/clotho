// 28.8: a bidirectional terminal of rtran is a scalar net or a bit-select, not a whole vector.
module top;
  wire [1:0] v, w;
  rtran t1 (v, w);
endmodule
