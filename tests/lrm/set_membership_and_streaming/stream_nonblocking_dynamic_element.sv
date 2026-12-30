// 10.4.2: an element of a queue cannot be written by a nonblocking assignment, inside a stream target either.
module top;
  byte q [$] = '{8'h00};
  initial {>>{q[0]}} <= 8'h11;
endmodule
