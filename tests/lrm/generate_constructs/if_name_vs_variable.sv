// 27.5: a block that is not selected still cannot have the name of another declaration.
module top;
  int u;
  if (0) begin : u end
endmodule
