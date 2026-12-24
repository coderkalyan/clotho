// 23.8 b: the empty array g of mid does not match g[0].v, so the search goes on to top.
module leaf;
  initial begin
    #1;
    $display("%0d", g[0].v);
  end
endmodule

module mid;
  for (genvar i = 0; i < 0; i++) begin : g
    int v;
  end
  leaf l();
endmodule

module top;
  for (genvar i = 0; i < 1; i++) begin : g
    int v = 7;
  end
  mid m();
endmodule
