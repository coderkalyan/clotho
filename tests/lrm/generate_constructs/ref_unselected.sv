// 27.5: a block that is not selected is not instantiated, so there is no u to refer to.
module top;
  if (0) begin : u int v; end
  initial $display("%0d", u.v);
endmodule
