// 27.4 Example 1, mod_a: two nested loops cannot use the same genvar.
module top;
  genvar i;
  for (i = 0; i < 2; i = i + 1) begin : a
    for (i = 0; i < 2; i = i + 1) begin : b end
  end
endmodule
