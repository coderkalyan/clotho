// 11.5.3, 6.5: the longest static prefix of v[i] is v, so a procedural write to
// it overlaps the continuous assignment to v[3:0] even while i is 6.
module t;
  logic [3:0] a = 4'h6;
  int         i = 6;
  logic [7:0] v;
  assign v[3:0] = a; initial v[i] = 1'b1;
  initial #1 $display("%b", v);
endmodule
