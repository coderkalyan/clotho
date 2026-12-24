// 27.3 footnote 35: a generate block in a checker cannot hold a net declaration.
checker c;
  if (1) begin : g wire w; end
endchecker

module top;
  c u();
endmodule
