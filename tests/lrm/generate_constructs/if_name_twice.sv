// 27.5: two conditional constructs cannot share a block name even if one block is not selected.
module top;
  if (1) begin : u end
  if (0) begin : u end
endmodule
