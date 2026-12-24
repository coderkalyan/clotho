// 27.4 Example 1, mod_c: two loops cannot share a block name even if their indices differ.
module top;
  genvar i;
  for (i = 1; i < 5; i = i + 1) begin : a end
  for (i = 10; i < 15; i = i + 1) begin : a end
endmodule
