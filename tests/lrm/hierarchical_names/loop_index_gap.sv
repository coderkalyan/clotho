// 23.6: 2 lies between the indices 1 and 4 but the loop never took it.
module top;
  for (genvar i = 4; i >= -2; i = i - 3) begin : g
    int v = i * 10;
  end

  initial begin
    #1;
    $display("%0d", g[2].v);
  end
endmodule
