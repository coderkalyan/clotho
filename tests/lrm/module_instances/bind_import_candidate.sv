// 23.11: a bind cannot cause the import of a wildcard candidate of the target.
package p;
  logic [7:0] px = 8'h5A;
endpackage

module tgt;
  import p::*;
endmodule

module mon(input logic [7:0] px);
endmodule

module top;
  tgt a();
  bind tgt mon chk(.px);
endmodule
