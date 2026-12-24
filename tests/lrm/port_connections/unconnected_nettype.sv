// 6.7.3: a net of an unresolved user-defined nettype without drivers has the
// default value of its data type, x for logic. The z of 23.3.3.3 is for ports
// with built-in net types.
nettype logic lnet;

module child(input lnet p);
endmodule

module top;
  child c(.p());

  initial #1 $display("%b", c.p);
endmodule
