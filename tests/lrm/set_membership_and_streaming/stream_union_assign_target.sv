// 11.4.14, 6.24.3: the object a stream is assigned to shall be of a bit-stream type; an unpacked union is not.
module top;
  union {
    byte first;
    int larger;
  } u;
  byte a = 8'h11;
  initial u = {>>{a}};
endmodule
