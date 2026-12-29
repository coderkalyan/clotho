// 10.4.2: an automatic variable cannot be written by a nonblocking assignment, inside a stream target either.
module top;
  initial begin
    automatic byte a = 8'h00;
    {>>{a}} <= 8'h11;
  end
endmodule
