// 27.4: the genvar takes the values 0, 1, 2, 0: a repeated value, and a loop that never ends.
module top;
  for (genvar i = 0; i < 5; i = (i + 1) % 3) begin : g end
endmodule
