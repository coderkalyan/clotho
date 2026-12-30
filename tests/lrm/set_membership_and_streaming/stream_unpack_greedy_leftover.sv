// Ruling on 11.4.14.4 with 11.4.14.3: 24 bits are left for 16-bit elements; they are neither dropped nor padded.
module top;
  byte h;
  shortint p [$];
  initial {>>{h, p}} = 32'h01020304;
endmodule
