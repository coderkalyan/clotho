// A variable driven by a continuous assignment has a procedural assignment too.
module top;
  logic a, v;
  assign v = a; initial v = 1'b0;
endmodule
