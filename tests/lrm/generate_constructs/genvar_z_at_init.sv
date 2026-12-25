// 27.4: the initialization sets a bit of the genvar to z.
module top;
  for (genvar i = 1'bz; i < 2; i = i + 1) begin : g end
endmodule
