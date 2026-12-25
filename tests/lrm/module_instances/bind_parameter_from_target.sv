// 23.11: the actual parameters of a bind are those of each target instance, not those of
// the same name where the bind stands.
module tgt #(parameter int N = 0);
endmodule

module mon #(parameter int P = 0);
endmodule

module top;
  localparam int N = 99;
  tgt #(1) a();
  tgt #(2) b();
  bind tgt mon #(.P(N)) chk();
  initial #1 $display("a: %0d, b: %0d", a.chk.P, b.chk.P);
endmodule
