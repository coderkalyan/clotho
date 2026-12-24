// A.8.4, A.9.3: a constant expression can name a parameter through the generate blocks that hold it.
module top;
  if (1) begin : a
    localparam W = 5;
  end
  for (genvar i = 1; i < 3; i++) begin : g
    localparam W = i * 4;
  end
  logic [a.W-1:0] x;
  logic [g[2].W-1:0] y;
  initial $display("%0d %0d", $bits(x), $bits(y));
endmodule
