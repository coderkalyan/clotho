// 11.5.1: a select returns the selected bits themselves; z stays z.
module t;
  logic [3:0] v = 4'b1z0x;
  int         i = 2;
  initial $display("%b %b", v[i], v[i -: 2]);
endmodule
