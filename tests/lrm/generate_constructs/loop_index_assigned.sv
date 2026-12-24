// 27.4, 6.20: the loop index in the block is a localparam, so a procedure cannot assign to it.
module top;
  for (genvar i = 0; i < 2; i++) begin : g initial i = 5; end
endmodule
