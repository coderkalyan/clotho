// 27.6: an unnamed block's assigned name cannot be used in a hierarchical name, even inside the block.
module top;
  if (1) begin int v = 1; initial $display("%0d", genblk1.v); end
endmodule
