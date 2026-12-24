// 11.4.14.1: a real is no bit-stream type, so streaming one is an error.
module top;
  real x;
  logic [63:0] r;
  initial r = {>>{x}};
endmodule
