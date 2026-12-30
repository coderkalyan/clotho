// 11.4.14.3: a source that is itself a stream is not widened for an unpack, so too few bits are an error there too.
module top;
  byte a, b, x;
  initial {>>{a, b}} = {>>{x}};
endmodule
