// 27.4: the iteration sets the genvar to x after one instance.
module top;
  for (genvar i = 0; i < 2; i = i + 1'bx) begin : g end
endmodule
