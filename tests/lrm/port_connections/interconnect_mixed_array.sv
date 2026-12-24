// 6.6.8, 23.3.3.7.1: the elements of an interconnect array may resolve to
// different net types, one a logic wire and one a real nettype, also when the
// array passes through an interconnect port.
nettype real real_net;

module logic_drive(output wire logic o);
  assign o = 1'b1;
endmodule

module real_drive(output real_net o);
  assign o = 2.5;
endmodule

module logic_sink(input wire logic p);
endmodule

module real_sink(input real_net p);
endmodule

module mid(input interconnect b[0:1]);
  logic_sink l(b[0]);
  real_sink r(b[1]);
endmodule

module top;
  interconnect bus[0:1];
  logic_drive l(bus[0]);
  real_drive r(bus[1]);
  mid m(bus);

  initial #1 $display("%b %0.1f", m.l.p, m.r.p);
endmodule
