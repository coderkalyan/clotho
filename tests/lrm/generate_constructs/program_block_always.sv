// 24.3 footnote 5: a generate block in a program cannot hold an always procedure.
program p;
  bit v;
  if (1) begin : g always_comb v = 1'b1; end
endprogram

module top;
  p u();
endmodule
