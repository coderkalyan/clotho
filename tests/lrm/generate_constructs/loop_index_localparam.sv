// 27.4: in each instance the loop index is a localparam holding that instance's value.
module top;
  for (genvar i = 1; i < 4; i++) begin : g
    localparam W = i * 2;
    logic [i:0] v;
  end
  initial begin
    $display("%0d %0d %0d", g[1].i, g[2].i, g[3].i);
    $display("%0d %0d %0d", $bits(g[1].v), $bits(g[2].v), $bits(g[3].v));
    $display("%0d", g[3].W);
  end
endmodule
