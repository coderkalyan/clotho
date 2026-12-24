// 11.4.14.3: a source with fewer bits than the targets need is an error, not an extension.
module top;
  int a, b, c;
  initial {>>{a, b, c}} = 23'b1;
endmodule
