// 23.11: a type name can override a type parameter in a bind when the scope of the bind
// and the target both see the same type under it.
package p;
  typedef logic [11:0] word_t;
endpackage

module tgt;
  import p::word_t;
  word_t v = 12'hABC;
endmodule

module mon #(parameter type T = logic) (input T d);
endmodule

module top;
  import p::word_t;
  tgt a();
  bind tgt mon #(.T(word_t)) chk(v);
  initial #1 $display("d=%h", a.chk.d);
endmodule
