// 26.3, 6.10: a wildcard-imported name in a port connection is that variable, not an implicit net.
package p;
  logic [7:0] level = 8'd200;
endpackage

module sink(input logic [7:0] i);
  initial #1 $display("i %0d", i);
endmodule

module top;
  import p::*;
  sink u(.i(level));
endmodule
