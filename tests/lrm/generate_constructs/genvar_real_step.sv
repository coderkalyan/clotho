// 27.4, 6.12.1: a real value assigned to a genvar is rounded: 1.5 gives 2 and 2.5 gives 3.
module top;
  for (genvar i = 1; i < 3; i = i + 0.5) begin : g
    initial #(i) $display("%0d", i);
  end
endmodule
