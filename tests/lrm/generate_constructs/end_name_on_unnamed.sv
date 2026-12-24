// 9.3.4: a name after end shall match the block's name, and this block has none.
module top;
  if (1) begin int v; end : g
endmodule
