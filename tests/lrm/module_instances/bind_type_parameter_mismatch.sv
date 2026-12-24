// 23.11: a type name that overrides a type parameter in a bind shall be a matching type in
// the scope of the bind and in the target.
module tgt;
  typedef logic [11:0] word_t;
  word_t v = 12'hABC;
endmodule

module mon #(parameter type T = logic) (input T d);
endmodule

module top;
  typedef logic [3:0] word_t;
  tgt a();
  bind tgt mon #(.T(word_t)) chk(v);
endmodule
