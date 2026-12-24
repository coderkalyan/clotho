// The longest static prefix of v[i] is v, so it overlaps the continuously driven v[0].
module top;
  logic a;
  logic [3:0] v;
  int i;
  assign v[0] = a; initial v[i] = 1'b0;
endmodule
