// A net of a nettype without a resolution function cannot have two drivers, and
// each output port connected to it is one.
nettype real real_net;

module child(output real o);
  initial o = 1.0;
endmodule

module top;
  real_net n; child a(n), b(n);
endmodule
