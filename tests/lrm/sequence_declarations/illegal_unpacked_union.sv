// 16.6: an unpacked union is not cast compatible with an integral type (6.24.3).
module top;
  bit clk;
  union {
    int a;
    bit [31:0] b;
  } u;

  cover property (@(posedge clk) u);
endmodule
