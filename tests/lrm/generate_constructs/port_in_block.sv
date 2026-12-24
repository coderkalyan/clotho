// 27.2: a generate block may not contain a port declaration, even as a name local to the block.
module top(a);
  input a;
  if (1) begin : g input a; end
endmodule
