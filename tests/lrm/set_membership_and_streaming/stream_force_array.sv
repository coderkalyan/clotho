// Ruling on 10.6.2: a forced variable shall be singular, so an unpacked array cannot be in the stream target.
module top;
  byte a [2];
  initial force {>>{a}} = 16'h0102;
endmodule
