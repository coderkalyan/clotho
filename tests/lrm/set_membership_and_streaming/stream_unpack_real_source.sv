// 11.4.14.3: the source of an unpack shall be of a bit-stream type, which real is not.
module top;
  byte a;
  real x;
  initial {>>{a}} = x;
endmodule
