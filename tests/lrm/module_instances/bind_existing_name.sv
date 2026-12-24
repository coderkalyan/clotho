// 23.11: the instance name of a bind shall not clash with a name of the target.
module tgt;
  logic [7:0] v = 8'h11, w = 8'h22;
endmodule

module mon(input logic [7:0] d);
endmodule

module top;
  tgt a();
  bind tgt mon w(v);
endmodule
