// 11.4.14.4: the range in a with shall be of integral type.
module top;
  byte a [0:5];
  byte q [$];
  initial q = {>>{a with [1:2.0]}};
endmodule
