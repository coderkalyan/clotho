// A.10 item 52: a stream may be the target of a nonblocking assignment.
module top;
  byte a = 0;
  byte b = 0;
  initial begin
    {>>{a, b}} <= 16'h1234;
    $display("before %h %h", a, b);
    #1 $display("after %h %h", a, b);
  end
endmodule
