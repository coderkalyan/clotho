// 27.5: a directly nested block's name is in the outer scope, where u is already declared.
module top;
  int u;
  if (1) if (1) begin : u end
endmodule
