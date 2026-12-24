// 23.11: a parameter of a bound instance shall not be used outside that instance where a
// constant expression is required.
module tgt #(parameter int N = 0);
endmodule

module mon #(parameter int P = 0);
endmodule

module top;
  tgt #(1) a();
  bind tgt mon #(.P(N)) chk();
  if (a.chk.P == 1) begin : g logic q; end
endmodule
