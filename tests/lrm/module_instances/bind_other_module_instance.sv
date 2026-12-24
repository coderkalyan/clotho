// 23.11: the instances listed in a bind shall be instances of its target module. x is an
// instance of another one.
module tgt;
endmodule

module other;
endmodule

module mon;
endmodule

module top;
  tgt a();
  other x();
endmodule

bind tgt : top.a, top.x mon chk();
