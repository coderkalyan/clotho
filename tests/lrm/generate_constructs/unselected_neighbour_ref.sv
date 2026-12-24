// 27.3, 27.4: an instance can refer to its neighbour; the branch not selected at 0 needs no g[-1].
module top;
  for (genvar i = 0; i < 3; i++) begin : g
    wire [7:0] s;
    if (i == 0)
      assign s = 1;
    else
      assign s = g[i-1].s * 3;
  end
  initial #1 $display("%0d %0d %0d", g[0].s, g[1].s, g[2].s);
endmodule
