// 27.4: a genvar does not exist in simulation and cannot be read outside a loop scheme.
module top;
  genvar i;
  for (i = 0; i < 2; i = i + 1) begin : g
  end
  initial $display("%0d", i);
endmodule
