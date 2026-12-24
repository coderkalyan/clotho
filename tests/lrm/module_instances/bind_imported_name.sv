// 23.11: a bind sees a name that the target has itself imported through a wildcard.
package p;
  logic [7:0] px = 8'h5A;
endpackage

module tgt;
  import p::*;
  wire [7:0] copy = px;
endmodule

module mon(input logic [7:0] px);
endmodule

module top;
  tgt a();
  bind tgt mon chk(.px);
  initial #1 $display("px=%h", a.chk.px);
endmodule
