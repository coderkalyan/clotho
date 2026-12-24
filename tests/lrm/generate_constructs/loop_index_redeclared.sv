// 27.4, 23.9: the block already declares a localparam named i, so it cannot declare i again.
module top;
  for (genvar i = 0; i < 2; i = i + 1) begin : g int i; end
endmodule
