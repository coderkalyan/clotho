// 28.8: a bidirectional terminal connects to a net, not to a variable.
module top;
  wire w;
  logic v;
  rtran t1 (w, v);
endmodule
