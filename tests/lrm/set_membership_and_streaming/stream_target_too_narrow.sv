// 11.4.14: a fixed-size target narrower than the stream is an error, not a truncation.
module top;
  int a, b, c;
  int j;
  initial j = {>>{a, b, c}};
endmodule
