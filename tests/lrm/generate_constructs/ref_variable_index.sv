// 23.6: an instance select shall be a constant expression, and n is a variable.
module top;
  int n = 0;
  for (genvar i = 0; i < 2; i = i + 1) begin : g int v; end
  initial $display("%0d", g[n].v);
endmodule
