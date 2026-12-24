// 27.4: the indices of a generate block array are the values the genvar took.
module top;
  for (genvar i = 4; i >= -2; i = i - 3) begin : g
    int v = i * 10;
  end

  initial begin
    #1;
    $display("g[4] %0d", g[4].v);
    $display("g[1] %0d", g[1].v);
    $display("g[-2] %0d", g[-2].v);
  end
endmodule
