// 6.20.2: an element of an array parameter, picked by a genvar, is itself a constant.
module top;
  parameter int W [0:2] = '{4, 1, 9};
  for (genvar i = 0; i < 3; i++) begin : g
    logic [W[i]-1:0] v;
    localparam int B = $bits(v);
  end
  initial $display("%0d %0d %0d", g[0].B, g[1].B, g[2].B);
endmodule
