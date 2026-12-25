// 27.5: an unnamed block's external name cannot be used in a hierarchical name from outside.
module top;
  if (1) int v = 1;
  initial $display("%0d", genblk1.v);
endmodule
