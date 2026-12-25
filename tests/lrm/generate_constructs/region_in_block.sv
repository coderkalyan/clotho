// 27.3: a generate region cannot stand inside a generate block.
module top;
  if (1) begin : g generate endgenerate end
endmodule
