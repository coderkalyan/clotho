// 27.4 Example 1, mod_b: a loop block's name is declared even when the loop creates no instance.
module top;
  logic a;
  for (genvar i = 1; i < 0; i = i + 1) begin : a end
endmodule
