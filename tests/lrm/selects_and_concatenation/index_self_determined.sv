// 11.5.1: an address is self-determined, so a sum of 2-bit operands wraps at
// 2 bits: 3 + 2 addresses bit 1, not bit 5.
module t;
  logic [1:0] a = 2'd3;
  logic [1:0] b = 2'd2;
  logic [7:0] v = 8'b0000_0010;
  initial $display("%b", v[a + b]);
endmodule
