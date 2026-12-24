// 11.4.14, 6.24.3: the stream is cast to the target's type, which shall not be an associative array.
module top;
  logic [15:0] a;
  byte aa [int];
  initial aa = {>>{a}};
endmodule
