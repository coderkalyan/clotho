// 23.3.3.7.1, Table 23-1: an interconnect port takes the type of the net outside,
// and passes it down to the wires below, which that net dominates.
module leaf(inout wire p, input i);
  assign p = i;
endmodule

module mid(inout interconnect p);
  leaf l0(p, 1'b0);
  leaf l1(p, 1'b1);
endmodule

module top;
  wor w;
  mid m(w);

  initial #1 $display("%b %b %b", w, m.l0.p, m.l1.p);
endmodule
