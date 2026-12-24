// 23.11: a defparam in a bound module can set a parameter below the bound instance. The
// target's own instance of the same name keeps its value.
module leaf #(parameter int P = 1);
endmodule

module tgt;
  leaf l();
endmodule

module mon;
  leaf l();
  defparam l.P = 5;
endmodule

module top;
  tgt a();
  bind tgt mon chk();
  initial #1 $display("bound: %0d, target: %0d", a.chk.l.P, a.l.P);
endmodule
