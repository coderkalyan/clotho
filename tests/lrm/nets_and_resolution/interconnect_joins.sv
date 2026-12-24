// 6.6.8, 6.7.1: an interconnect net, here with a packed dimension, joins the ports of
// instances.
module src(output wire logic [1:0] o);
  assign o = 2'b10;
endmodule

module snk(input wire logic [1:0] i);
  initial #1 $display("%b", i);
endmodule

module top;
  interconnect [1:0] n;
  src s (n);
  snk k (n);
endmodule
