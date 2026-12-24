// 11.4.14.4: with applies to a one-dimensional unpacked array only.
module top;
  byte m [2][2];
  logic [31:0] r;
  initial r = {>>{m with [0:1]}};
endmodule
