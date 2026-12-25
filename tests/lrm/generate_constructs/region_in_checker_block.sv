// 27.3: a generate region cannot stand inside a generate block, in a checker either.
checker c;
  if (1) begin : g generate endgenerate end
endchecker

module top;
  c u();
endmodule
