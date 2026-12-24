// 27.4, 10.7: a genvar is an integer, so adding 1 to the largest value makes it negative.
module top;
  for (genvar i = 2147483646; i > 0; i = i + 1) begin : g
    initial #(i - 2147483645) $display("%0d", i);
  end
endmodule
