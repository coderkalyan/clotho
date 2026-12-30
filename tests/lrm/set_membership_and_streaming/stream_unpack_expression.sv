// 11.4.14.3: a stream is unpacked into variables; a sum, which can be packed, cannot be a target.
module top;
  byte a, b;
  initial {>>{a + b}} = 8'h11;
endmodule
