// 11.4.14.4: with applies to a one-dimensional unpacked array, not to a packed one.
module top;
  logic [7:0] v;
  logic [7:0] r;
  initial r = {>>{v with [3:0]}};
endmodule
