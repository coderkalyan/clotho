// 11.4.12: concatenation joins bits, so x and z pass through unchanged and
// do not spread to their neighbours.
module t;
  logic [3:0] p = 4'b1x0z;
  initial $display("%b", {p[3:2], 1'bz, p});
endmodule
