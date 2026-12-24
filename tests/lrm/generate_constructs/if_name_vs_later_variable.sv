// 27.5: a block name conflicts with another declaration of the scope that comes after it, too.
module top;
  if (0) begin : u end int u;
endmodule
