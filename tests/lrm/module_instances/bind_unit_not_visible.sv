// 23.11: declarations in $unit are not visible in a bind statement.
localparam int N = 7;

module tgt;
endmodule

module mon #(parameter int P = 0);
endmodule

module top;
  tgt a();
  bind tgt mon #(.P(N)) chk();
endmodule
