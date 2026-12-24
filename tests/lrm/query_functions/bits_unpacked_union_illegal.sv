// 20.6.2, 6.24.3: an unpacked union is not a bit-stream type.
module top;
  union {int i; byte b;} u;
  initial $display("%0d", $bits(u));
endmodule
