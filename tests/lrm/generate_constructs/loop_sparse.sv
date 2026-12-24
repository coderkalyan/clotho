// 27.4: the genvar's values index the instances; they can have gaps, descend and be negative.
module top;
  for (genvar i = 4; i >= -2; i = i - 3) begin : g
    int v = i * 10;
  end
  initial $display("%0d %0d %0d", g[4].v, g[1].v, g[-2].v);
endmodule
