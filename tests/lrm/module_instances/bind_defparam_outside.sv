// 23.11, 23.10.1: a defparam in a bound module shall not reach a parameter outside the
// hierarchy of the bound instance.
module leaf #(parameter int P = 1);
endmodule

module tgt;
  leaf l();
endmodule

module mon;
  leaf l();
  defparam top.a.l.P = 5;
endmodule

module top;
  tgt a();
  bind tgt mon chk();
endmodule
