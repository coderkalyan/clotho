// 27.3: a begin-end block is not a generate item; it occurs only as the block of a construct.
module top;
  generate begin : g int v; end endgenerate
endmodule
