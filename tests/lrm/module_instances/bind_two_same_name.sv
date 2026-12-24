// 23.11: two binds shall not introduce the same instance name into one target. Both are on
// one line, as either could be reported.
module tgt;
  logic [7:0] v = 8'h11, w = 8'h22;
endmodule

module mon(input logic [7:0] d);
endmodule

module top;
  tgt a();
  bind tgt mon chk(v); bind tgt mon chk(w);
endmodule
