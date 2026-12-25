// 27.4, 23.8 a: the module's own array g is declared although empty, so the search ends there.
module leaf;
  for (genvar i = 0; i < 0; i++) begin : g
    int v;
  end

  initial begin
    #1;
    $display("%0d", g[0].v);
  end
endmodule

module top;
  for (genvar i = 0; i < 1; i++) begin : g
    int v = 7;
  end
  leaf l();
endmodule
